#include "AgentPresence.h"
#include <windows.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace graft::presence;
using namespace winrt::Windows::Data::Json;
namespace fs = std::filesystem;
void check(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
struct Server {
    std::wstring prefix = LR"(\\.\pipe\graft-rpc-test-)" + std::to_wstring(GetCurrentProcessId()) + L"-";
    HANDLE pipe = CreateNamedPipeW((prefix + L"0").c_str(), PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE | PIPE_WAIT,
                                   2, 8192, 8192, 500, nullptr);
    ~Server() { CloseHandle(pipe); }
    void read(void* data, DWORD size) {
        auto dst = static_cast<char*>(data);
        while (size) {
            DWORD count{};
            check(ReadFile(pipe,dst,size,&count,nullptr) && count, "Client disconnected");
            dst += count; size -= count;
        }
    }
    std::string frame(DWORD opcode) {
        DWORD h[2]{};
        read(h,sizeof h);
        check(h[0] == opcode && h[1] < 8192, "Incorrect IPC header");
        std::string body(h[1],0);
        read(body.data(),h[1]);
        return body;
    }
    void send(DWORD opcode,std::string body) {
        DWORD h[2]{opcode,static_cast<DWORD>(body.size())}, n{};
        check(WriteFile(pipe,h,sizeof h,&n,nullptr) && WriteFile(pipe,body.data(),h[1],&n,nullptr), "Fake Discord write failed");
    }
    JsonObject command() {
        auto body=frame(1);
        check(body.find("secret")==body.npos,"Private event data in RPC");
        auto cmd=JsonObject::Parse(winrt::to_hstring(body));
        check(cmd.GetNamedString(L"cmd")==L"SET_ACTIVITY","Expected SET_ACTIVITY");
        auto args=cmd.GetNamedObject(L"args");
        check(args.GetNamedNumber(L"pid")==GetCurrentProcessId(),"Wrong process");
        send(1,"{\"cmd\":\"SET_ACTIVITY\",\"evt\":null,\"nonce\":\""+winrt::to_string(cmd.GetNamedString(L"nonce"))+"\"}");
        return args;
    }
};
int main() {
    winrt::init_apartment();
    try {
        check(validId(defaultApplicationId()),"Missing default Discord application");
        Preferences prefs{L"123456789012345678",true};
        check(validId(prefs.id) && !validId(L"") && !validId(L"12345678901234567x") &&
              !validId(L"99999999999999999999"),"Application ID validation");
        std::string call=R"({"type":"response_item","payload":{"type":"custom_tool_call","name":"apply_patch","input":"secret"}})";
        std::string finish=R"({"type":"event_msg","payload":{"type":"task_complete"}})";
        std::string tool=R"({"type":"assistant","message":{"stop_reason":null,"content":[{"type":"tool_use","name":"Read","input":{"file":"secret"}}]}})";
        check(classify(call+"\n{",true)==Phase::Editing,"Partial event");
        check(classify(call+"\n"+finish,true)==Phase::Idle,"Completed Codex turn");
        check(classify(tool,false)==Phase::Reading,"Claude tool");
        check(classify(tool+"\n"+R"({"type":"assistant","message":{"stop_reason":"end_turn"}})",false)==Phase::Idle,"Claude end");
        Activity sample{Agent::Codex,Phase::Running,123};
        auto out=describe(sample,prefs);
        check(out.name==L"Codex" && out.details==L"Running tools" && out.start==123,"Agent preview");
        auto hidden=describe(sample,{L"",false,false,false});
        check(hidden.details==L"Working on a task" && !hidden.start,"Privacy");
        check(describe({},prefs)==Display{},"Idle visibility");
        auto dir=fs::temp_directory_path()/(L"graft-presence-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
        auto sessions=dir/"sessions", projects=dir/"projects";
        auto a=sessions/"2026"/"01"/"01"/"rollout-secret.jsonl", b=projects/"secret"/"agent.jsonl";
        fs::create_directories(a.parent_path()); fs::create_directories(b.parent_path());
        std::ofstream(a)<<call;
        std::ofstream(b)<<tool;
        auto live=detect(sessions,projects);
        check(live.codex.active() && live.claude.active(),"Missing live agents");
        live.latest=Agent::Claude;
        check(selectAgent(live,prefs).agent==Agent::Claude,"Latest agent");
        prefs.preferred=Agent::Codex;
        check(selectAgent(live,prefs).agent==Agent::Codex,"Preferred agent");
        prefs.preferred=Agent::Recent;
        fs::last_write_time(b,fs::file_time_type::clock::now()-std::chrono::minutes(5));
        check(!detect(sessions,projects).claude.active(),"Stale agent visible");
        check(SetEnvironmentVariableW(L"CODEX_HOME",dir.c_str()) && SetEnvironmentVariableW(L"CLAUDE_CONFIG_DIR",dir.c_str()),"Fixture paths");
        Server server;
        {
            Client client(server.prefix);
            prefs.enabled=false;
            client.configure(prefs,true);
            for(int i=0;i<200 && !client.status().activity.active();++i) Sleep(10);
            check(client.status().activity.agent==Agent::Codex,"Live preview missing");
            prefs.enabled=true;
            client.configure(prefs,false);
            check(ConnectNamedPipe(server.pipe,nullptr)||GetLastError()==ERROR_PIPE_CONNECTED,"Pipe connection");
            auto handshake=JsonObject::Parse(winrt::to_hstring(server.frame(0)));
            check(handshake.GetNamedString(L"client_id")==prefs.id && handshake.GetNamedNumber(L"v")==1,"Handshake");
            server.send(3,"ping");
            check(server.frame(4)=="ping","Pong");
            server.send(1,R"({"evt":"READY"})");
            auto activity=server.command().GetNamedObject(L"activity");
            check(activity.GetNamedString(L"details")==L"Editing code" && !activity.HasKey(L"state") &&
                activity.GetNamedObject(L"timestamps").GetNamedNumber(L"start")>0,"Presence payload");
            for(int i=0;i<100 && !client.status().message.starts_with(L"Discord accepted");++i) Sleep(10);
            check(client.status().message.starts_with(L"Discord accepted"),"Missing acknowledgement");
            check(activity.GetNamedString(L"name")==L"Codex" &&
                  activity.GetNamedObject(L"assets").GetNamedString(L"large_image").ends_with(L"/codex-color.png"),"Codex identity");
            std::ofstream(b)<<tool;
            std::ofstream(a)<<finish;
            auto reading=server.command().GetNamedObject(L"activity");
            check(reading.GetNamedString(L"details")==L"Reading files" &&
                  reading.GetNamedString(L"name")==L"Claude Code" &&
                  reading.GetNamedObject(L"assets").GetNamedString(L"large_image").ends_with(L"/claudecode-color.png"),
                  "Claude activity mismatch on shared connection");
            prefs.enabled=false;
            client.configure(prefs,false);
            check(server.command().GetNamedValue(L"activity").ValueType()==JsonValueType::Null,"Disable did not clear Discord");
        }
        fs::remove_all(dir);
        std::cout<<"PASS: agent classification, privacy, preview, Discord IPC, acknowledgement and clear\n";
    } catch(std::exception const& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
