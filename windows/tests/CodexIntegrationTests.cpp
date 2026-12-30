#include "CodexIntegration.h"
#include "State.h"
#include <winrt/Windows.Foundation.Collections.h>
#include <chrono>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

using namespace graft;
using namespace winrt::Windows::Data::Json;
namespace {
void check(bool condition, char const* message) { if (!condition) throw std::runtime_error(message); }
template<class Error = std::exception, class Action> void throws(Action action, char const* message) {
    bool caught = false; try { action(); } catch (Error const&) { caught = true; } check(caught, message);
}
double now() { return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count(); }
JsonObject fixture(double used = 95, double count = 2) {
    auto root = JsonObject::Parse(LR"({"accountId":"test-account-one","rateLimitsByLimitId":{"codex":{"primary":{"usedPercent":95,"windowDurationMins":300},"secondary":{"usedPercent":20,"windowDurationMins":10080}}},"rateLimitResetCredits":{"availableCount":2,"credits":[]},"account":{"email":"private@example.invalid","accessToken":"private-token-do-not-return"}})");
    auto core = root.GetNamedObject(L"rateLimitsByLimitId").GetNamedObject(L"codex");
    core.GetNamedObject(L"primary").Insert(L"usedPercent", JsonValue::CreateNumberValue(used));
    for (auto key : {L"primary", L"secondary"}) core.GetNamedObject(key).Insert(L"resetsAt", JsonValue::CreateNumberValue(now() + 3600));
    root.GetNamedObject(L"rateLimitResetCredits").Insert(L"availableCount", JsonValue::CreateNumberValue(count));
    return root;
}
void summaries() {
    auto summary = codex_detail::summarizeUsage(fixture());
    check(summary.GetNamedBoolean(L"available") && summary.GetNamedBoolean(L"eligible") && summary.GetNamedBoolean(L"canReset"), "Fresh eligible usage not recognized");
    check(summary.GetNamedNumber(L"availableResetCount") == 2, "Credit count incorrectly taken from detail rows");
    auto windows = summary.GetNamedArray(L"windows");
    check(windows.Size() == 2 && windows.GetObjectAt(0).GetNamedNumber(L"remainingPercent") == 5, "Remaining usage is incorrect");
    auto encoded = std::wstring(summary.Stringify());
    check(encoded.find(L"private") == encoded.npos && encoded.find(L"accessToken") == encoded.npos, "Non-usage account data escaped the summary");
    check(summary.GetNamedString(L"accountBinding").size() == 64 && encoded.find(L"test-account-one") == encoded.npos, "Account identity was not privately bound");
    check(codex_detail::summarizeUsage(fixture(90)).GetNamedBoolean(L"eligible"), "Ten-percent threshold was excluded");
    check(codex_detail::summarizeUsage(fixture(35)).GetNamedBoolean(L"canReset"), "Windows blocked a reset above 10 percent remaining");
    check(!codex_detail::summarizeUsage(fixture(95, 0)).GetNamedBoolean(L"canReset"), "No-credit account can consume a reset");

    auto unknown = fixture(); unknown.Insert(L"rateLimitResetCredits", JsonValue::CreateNullValue());
    auto unknownSummary = codex_detail::summarizeUsage(unknown);
    check(!unknownSummary.HasKey(L"availableResetCount") && !unknownSummary.GetNamedBoolean(L"canReset"), "Missing count was treated as zero or usable");
    auto absent = codex_detail::summarizeUsage(JsonObject());
    check(!absent.GetNamedBoolean(L"available") && !absent.GetNamedBoolean(L"eligible"), "Unknown windows treated as current usage");
    auto anonymous = fixture(); anonymous.Insert(L"accountId", JsonValue::CreateNullValue());
    check(!codex_detail::summarizeUsage(anonymous).GetNamedBoolean(L"canReset"), "Unknown account enabled consumption");

    auto unrelated = fixture(); auto buckets = unrelated.GetNamedObject(L"rateLimitsByLimitId");
    auto core = buckets.GetNamedObject(L"codex"); buckets.Clear(); buckets.Insert(L"codex_other", core);
    unrelated.Insert(L"rateLimits", core);
    check(!codex_detail::summarizeUsage(unrelated).GetNamedBoolean(L"eligible"), "Unrelated bucket allowed a core reset");
    auto legacy = fixture(); legacy.Insert(L"rateLimits", legacy.GetNamedObject(L"rateLimitsByLimitId").GetNamedObject(L"codex")); legacy.Remove(L"rateLimitsByLimitId");
    check(codex_detail::summarizeUsage(legacy).GetNamedBoolean(L"eligible"), "Legacy core usage did not work");
    auto expired = fixture(); expired.GetNamedObject(L"rateLimitsByLimitId").GetNamedObject(L"codex").Remove(L"secondary"); expired.GetNamedObject(L"rateLimitsByLimitId").GetNamedObject(L"codex").GetNamedObject(L"primary").Insert(L"resetsAt", JsonValue::CreateNumberValue(now() - 1));
    check(!codex_detail::summarizeUsage(expired).GetNamedBoolean(L"eligible"), "Expired usage accepted for consumption");
    auto weekly = fixture(1); weekly.GetNamedObject(L"rateLimitsByLimitId").GetNamedObject(L"codex").GetNamedObject(L"secondary").Insert(L"usedPercent", JsonValue::CreateNumberValue(99));
    check(codex_detail::summarizeUsage(weekly).GetNamedBoolean(L"eligible"), "Weekly threshold not recognized");
    auto shortWindow = fixture(); shortWindow.GetNamedObject(L"rateLimitsByLimitId").GetNamedObject(L"codex").Remove(L"secondary"); shortWindow.GetNamedObject(L"rateLimitsByLimitId").GetNamedObject(L"codex").GetNamedObject(L"primary").Insert(L"windowDurationMins", JsonValue::CreateNumberValue(15));
    check(!codex_detail::summarizeUsage(shortWindow).GetNamedBoolean(L"eligible"), "Unrelated short quota window allowed reset");
}
void automaticResets() {
    auto directory=std::filesystem::temp_directory_path()/detail::NewToken();
    State state(directory);
    auto response=fixture();
    auto binding=codex_detail::summarizeUsage(response).GetNamedString(L"accountBinding");
    auto rows=response.GetNamedObject(L"rateLimitResetCredits").GetNamedArray(L"credits");
    auto add=[&](wchar_t const* id,double after){
        JsonObject row;
        row.Insert(L"id",JsonValue::CreateStringValue(id));
        row.Insert(L"status",JsonValue::CreateStringValue(L"available"));
        row.Insert(L"expiresAt",JsonValue::CreateNumberValue(std::floor(now())+after));
        rows.Append(row);
    };
    add(L"expired",-1);add(L"later",800);
    int reads=0,spends=0;
    std::wstring saved;
    auto running=[] {return true;};
    auto transport=[&](std::wstring_view method, JsonObject const& params)->JsonObject{
        if(method==L"account/rateLimits/read"){++reads;return response;}
        ++spends;
        check(params.GetNamedString(L"creditId")==L"earliest","Wrong credit chosen");
        auto key=std::wstring(params.GetNamedString(L"idempotencyKey"));
        if(saved.empty()){saved=key;throw std::runtime_error("lost reply");}
        check(key==saved,"Automatic retry changed ID");
        return JsonObject::Parse(LR"({"outcome":"reset"})");
    };
    codex_detail::monitor(transport,state,running);
    check(!reads&&!spends,"Disabled monitor contacted Codex");
    state.setLocal(L"codexAutoBinding",JsonValue::CreateStringValue(binding));
    state.setLocal(L"codexAutoUseResetsEnabled",JsonValue::CreateBooleanValue(true));
    codex_detail::monitor(transport,state,running);
    check(reads==1&&!spends,"Early consumption");
    add(L"second",290);add(L"earliest",120);
    response.Insert(L"accountId",JsonValue::CreateStringValue(L"other"));
    check(codex_detail::monitor(transport,state,running).GetNamedString(L"outcome")==L"accountChanged"&&!spends,"Account switch guard failed");
    response.Insert(L"accountId",JsonValue::CreateStringValue(L"test-account-one"));
    state.setLocal(L"codexResetPendingAttempt",JsonValue::CreateStringValue(L"manual"));
    codex_detail::monitor(transport,state,running);
    check(!spends,"Manual attempt was in progress");
    state.setLocal(L"codexResetPendingAttempt",JsonValue::CreateStringValue(L""));
    auto slot=response.GetNamedObject(L"rateLimitsByLimitId").GetNamedObject(L"codex").GetNamedObject(L"primary");
    slot.Insert(L"usedPercent",JsonValue::CreateNumberValue(35));
    response.GetNamedObject(L"rateLimitResetCredits").Insert(L"availableCount",JsonValue::CreateNumberValue(0));
    codex_detail::monitor(transport,state,running);
    check(!spends,"Empty inventory was charged");
    response.GetNamedObject(L"rateLimitResetCredits").Insert(L"availableCount",JsonValue::CreateNumberValue(2));
    // Leave 65% remaining for the actual dispatch and retry below.
    int checks=0;
    codex_detail::monitor(transport,state,[&]{return ++checks<2;});
    check(!spends,"Disabled mid-check still dispatched");
    throws([&]{codex_detail::monitor(transport,state,running);},"Lost reply treated as success");
    State restarted(directory);
    check(codex_detail::monitor(transport,restarted,running).GetNamedString(L"outcome")==L"reset"&&spends==2,"Retry did not reconcile");
    rows.RemoveAt(2);
    codex_detail::monitor(transport,restarted,running);
    check(spends==2,"Terminal attempt repeated");
    std::filesystem::remove_all(directory);
}
void consumptionGuards() {
    unsigned calls = 0;
    codex_detail::Rpc unexpected = [&](auto, auto const&) -> JsonObject { ++calls; throw std::runtime_error("Unexpected transport call"); };
    auto rejected = codex_detail::consumeReset(unexpected, L"", L"", false, false);
    check(rejected.GetNamedString(L"outcome") == L"notConfirmed" && calls == 0, "Missing approval contacted Codex");
    throws([&] { codex_detail::consumeReset(unexpected, L"invalid\nkey", L"", true, false); }, "Invalid attempt ID accepted");
    check(calls == 0, "Invalid attempt contacted Codex");

    std::vector<std::wstring> methods; constexpr std::wstring_view key = L"5b152b10-7140-4e2e-a231-560b80272220";
    auto rpc = [&](std::wstring_view method, JsonObject const& params) {
        methods.emplace_back(method);
        if (method == L"account/rateLimits/read") return fixture();
        check(method == L"account/rateLimitResetCredit/consume", "Unexpected method requested");
        check(params.GetNamedString(L"idempotencyKey") == key && params.Size() == 1, "Attempt changed or credentials were included");
        return JsonObject::Parse(LR"({"outcome":"reset"})");
    };
    auto binding = std::wstring(codex_detail::summarizeUsage(fixture()).GetNamedString(L"accountBinding"));
    unsigned switchedCalls = 0;
    auto switchedAccount = [&](std::wstring_view method, JsonObject const&) { ++switchedCalls; check(method == L"account/rateLimits/read", "Switched account reached consume"); auto response = fixture(); response.Insert(L"accountId", JsonValue::CreateStringValue(L"different-account")); return response; };
    throws([&] { codex_detail::consumeReset(switchedAccount, std::wstring(key), binding, true, true); }, "Pending attempt consumed on another account");
    check(switchedCalls == 1, "Reconciliation did not check the account freshly");
    auto result = codex_detail::consumeReset(rpc, std::wstring(key), binding, true, false);
    check(result.GetNamedString(L"outcome") == L"reset" && result.GetNamedBoolean(L"terminal"), "Successful outcome lost");
    check(methods.size() == 3 && methods[0] == L"account/rateLimits/read" && methods[1] == L"account/rateLimitResetCredit/consume" && methods[2] == L"account/rateLimits/read", "Fresh check / consumption / refresh ordering incorrect");

    methods.clear(); auto noCreditRpc = [&](std::wstring_view method, JsonObject const&) { methods.emplace_back(method); return fixture(99, 0); };
    check(codex_detail::consumeReset(noCreditRpc, std::wstring(key), binding, true, false).GetNamedString(L"outcome") == L"noCredit" && methods.size() == 1, "No-credit precheck consumed");
    methods.clear();
    auto serverDecision = [&](std::wstring_view method, JsonObject const&) {
        methods.emplace_back(method);
        if (method == L"account/rateLimits/read") return fixture(0, 2);
        return JsonObject::Parse(LR"({"outcome":"nothingToReset"})");
    };
    check(codex_detail::consumeReset(serverDecision, std::wstring(key), binding, true, false).GetNamedString(L"outcome") == L"nothingToReset" && methods.size() == 3, "Server eligibility decision not respected");
    unsigned unknownCalls = 0;
    auto unknownCredits = [&](std::wstring_view method, JsonObject const&) { ++unknownCalls; check(method == L"account/rateLimits/read", "Unknown credits reached consumption"); auto response = fixture(); response.Insert(L"rateLimitResetCredits", JsonValue::CreateNullValue()); return response; };
    throws([&] { codex_detail::consumeReset(unknownCredits, std::wstring(key), binding, true, false); }, "Unknown credit count was treated as a known outcome");
    check(unknownCalls == 1, "Unknown-credit guard contacted consumption");

    bool dispatched = false;
    auto uncertainRpc = [&](std::wstring_view method, JsonObject const&) -> JsonObject { if (method == L"account/rateLimits/read") return fixture(); dispatched = true; throw std::runtime_error("Connection lost"); };
    throws<CodexResetUncertain>([&] { codex_detail::consumeReset(uncertainRpc, std::wstring(key), binding, true, false); }, "Uncertain dispatch was not retained");
    check(dispatched, "Uncertain test did not reach dispatch");
    methods.clear(); auto reconcile = [&](std::wstring_view method, JsonObject const& params) { methods.emplace_back(method); if (method == L"account/rateLimitResetCredit/consume") { check(params.GetNamedString(L"idempotencyKey") == key, "Reconciliation changed the key"); return JsonObject::Parse(LR"({"outcome":"alreadyRedeemed"})"); } return fixture(0, 0); };
    check(codex_detail::consumeReset(reconcile, std::wstring(key), binding, true, true).GetNamedString(L"outcome") == L"alreadyRedeemed" && methods[0] == L"account/rateLimits/read" && methods[1] == L"account/rateLimitResetCredit/consume", "Pending attempt incorrectly blocked by post-reset usage");

    unsigned reads = 0;
    auto refreshFailure = [&](std::wstring_view method, JsonObject const&) { if (method == L"account/rateLimits/read") { if (++reads > 1) throw std::runtime_error("Refresh failed"); return fixture(); } return JsonObject::Parse(LR"({"outcome":"reset"})"); };
    auto succeeded = codex_detail::consumeReset(refreshFailure, std::wstring(key), binding, true, false);
    check(succeeded.GetNamedString(L"outcome") == L"reset" && succeeded.GetNamedBoolean(L"usageRefreshFailed"), "Refresh failure erased confirmed consumption");
    auto unknownOutcome = [&](std::wstring_view method, JsonObject const&) { return method == L"account/rateLimits/read" ? fixture() : JsonObject::Parse(LR"({"outcome":"newServerOutcome"})"); };
    throws<CodexResetUncertain>([&] { codex_detail::consumeReset(unknownOutcome, std::wstring(key), binding, true, false); }, "Unknown outcome treated as failure or success");
    auto rejectedMethod = [&](std::wstring_view method, JsonObject const&) -> JsonObject { if (method == L"account/rateLimits/read") return fixture(); throw CodexRequestRejected("Unsupported method"); };
    throws<CodexRequestRejected>([&] { codex_detail::consumeReset(rejectedMethod, std::wstring(key), binding, true, false); }, "Definitive protocol rejection became uncertain");
}
}
int main(int argc, char**) {
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        if (argc > 1) {
            auto status = CodexIntegration::readUsage();
            std::cout << winrt::to_string(status.Stringify()) << '\n';
            return status.GetNamedBoolean(L"available", false) ? 0 : 2;
        }
        summaries(); consumptionGuards(); automaticResets();
        check(CodexIntegration::consumeReset(L"", L"", false).GetNamedString(L"outcome") == L"notConfirmed", "Public guard contacted CLI");
        std::cout << "PASS: Codex usage summaries, privacy filtering, confirmation/eligibility guards, idempotency, uncertainty, and refresh outcomes (fake transport only)\n";
        return 0;
    } catch (winrt::hresult_error const& error) { std::cerr << winrt::to_string(error.message()) << '\n'; return 1; }
    catch (std::exception const& error) { std::cerr << error.what() << '\n'; return 1; }
}
