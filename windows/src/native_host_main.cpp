#include <windows.h>
#include <winrt/base.h>
#include "State.h"
#include "NativeHost.h"
#include <cstdio>

int main() {
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        graft::State state;
        const auto code = graft::RunNativeHost(state);
        winrt::uninit_apartment();
        return code;
    } catch (winrt::hresult_error const& error) {
        std::fwprintf(stderr, L"Graft native host: %ls\n", error.message().c_str());
        return 1;
    } catch (std::exception const& error) {
        std::fprintf(stderr, "Graft native host: %s\n", error.what());
        return 1;
    }
}
