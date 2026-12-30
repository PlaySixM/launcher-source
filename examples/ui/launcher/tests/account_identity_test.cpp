#include "../account_identity.hpp"
#include <cstdio>

int main() {
    struct Case { const char* json; const char* name; bool needsUsername; };
    for (const auto& row : {
        Case{R"({"display_name":"Legacy"})", "Legacy", false},
        Case{R"({"display_name":"Legacy","public_username":null})", "Legacy", true},
        Case{R"({"display_name":"Legacy","public_username":""})", "Legacy", true},
        Case{R"({"display_name":"Legacy","public_username":"Marina"})", "Marina", false}
    }) {
        auto me = msix::ui::json::parse(row.json);
        if (!me) return 1;
        const auto actual = sixm::launcher::account_identity(me.value());
        if (actual.displayName != row.name || actual.needsUsername != row.needsUsername) {
            std::puts("Unexpected multiplayer account identity");
            return 1;
        }
    }
    using sixm::launcher::sign_in_link;
    const auto link = sign_in_link("https://example.org/launcher/sign-in/", 55222, "St-ate_1", "Chal-lenge_2");
    if (link != "https://example.org/launcher/sign-in/?r=55222.St-ate_1.Chal-lenge_2&port=55222&state=St-ate_1&code_challenge=Chal-lenge_2" ||
        link.substr(0, link.find('&')) != "https://example.org/launcher/sign-in/?r=55222.St-ate_1.Chal-lenge_2" ||
        sign_in_link("https://x.test/?a=1", 1, "s", "c") != "https://x.test/?a=1&r=1.s.c&port=1&state=s&code_challenge=c") {
        std::puts("Unexpected sign-in link");
        return 1;
    }
    return 0;
}
