// Controls page (controls.hpp): key and pad names, reading and writing the lines of keys.cfg, voice.cfg and the SixM
// Menu's settings.ini (other lines kept), which keys each action may use, conflicts, swaps and defaults. No files.
#include "../controls.hpp"
#include <cstdio>

static int failures = 0;
static void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL %s\n", what);
        ++failures;
    }
}

int main() {
    using namespace sixm::launcher::controls;

    // ---- names -------------------------------------------------------------------------------------------------------
    check(key_name(0x77) == "F8" && key_name(0x21) == "Page Up" && key_name(0x59) == "Y" && key_name(0) == "None", "key names");
    check(key_from_name("F8") == 0x77 && key_from_name("page up") == 0x21 && key_from_name(" Num 9 ") == 0x69, "names read in any case");
    check(key_from_name("0x77") == 0x77 && key_from_name("0xZZ") == 0 && key_from_name("Banana") == 0, "hex codes; unknown is 0");
    check(pad_name(0x0204) == "RB+Left" && pad_name(0) == "None", "pad names in the menu's order");
    check(pad_from_name("RB+Left") == 0x0204 && pad_from_name("left + rb") == 0x0204, "pad combos in any order and case");
    check(pad_from_name("RB+RB") == 0 && pad_from_name("RB+Nope") == 0 && pad_from_name("") == 0, "bad combos are 0");

    // ---- lines -------------------------------------------------------------------------------------------------------
    check(get_line("a=1\n# b=2\n b = 3 \r\n", "b") == std::optional<std::string>("3"), "a line's value, trimmed; comments skipped");
    check(get_line("a=1\na=2\n", "a") == std::optional<std::string>("2"), "the last line wins, as the programs read it");
    check(!get_line("a=1\n", "b"), "a missing line");
    check(set_line("mode=open\nptt_key=78\ninput_volume=90\n", "ptt_key", "66") == "mode=open\nptt_key=66\ninput_volume=90\n",
          "a line replaced in place, the rest kept");
    check(set_line("x=1\r\nk=2\r\nk=3\r\n", "k", "9") == "x=1\r\nk=9\r\n", "CRLF kept; repeated lines removed");
    check(set_line("x=1", "k", "9") == "x=1\nk=9\n", "a missing line appended after a last line without an end");

    // ---- reading the files ---------------------------------------------------------------------------------------------
    {
        auto b = defaults();
        read_keys_cfg(b, "chat=33\nplayers=89\n");
        check(binding(b, "chat")->key == kPageUp && binding(b, "players")->key == kY, "keys.cfg swapped keys read");
        read_keys_cfg(b, "chat=33\nplayers=33\n");
        check(binding(b, "chat")->key == kY && binding(b, "players")->key == kPageUp, "keys.cfg: one key twice is the defaults (as the client)");
        read_keys_cfg(b, "chat=13\n");
        check(binding(b, "chat")->key == kY, "keys.cfg: a key the game doesn't pass is ignored");
        read_voice_cfg(b, "mode=open\nptt_key=66\nptt_pad=4096\n");
        check(binding(b, "push_to_talk")->key == 66 && binding(b, "push_to_talk")->pad == 0x1000, "voice.cfg push to talk read");
        read_voice_cfg(b, "ptt_key=999\nptt_pad=3072\n");
        check(binding(b, "push_to_talk")->key == kN && binding(b, "push_to_talk")->pad == 0, "voice.cfg: bad key is N; LT/RT bits dropped");
        read_menu_ini(b, "menu_key=Home\nnoclip_key=none\nspooner_key=auto\nwaypoint_key=G\nmenu_pad=LB+Down\nnoclip_pad=A+B\nclean_key=W\n");
        check(binding(b, "menu")->key == kHome && binding(b, "noclip")->key == 0 && binding(b, "spooner")->key == kHome &&
                  binding(b, "waypoint")->key == 'G' && binding(b, "clean")->key == 0,
              "settings.ini keys: names, none, auto; W refused");
        check(binding(b, "menu")->pad == 0x0102 && binding(b, "noclip")->pad == 0x3000, "settings.ini pad combos");
        auto d = defaults();
        read_menu_ini(d, "menu_key=none\nmenu_pad=none\n");
        check(binding(d, "menu")->key == kF8 && binding(d, "menu")->pad == (kPadRB | kPadLeft), "the menu always has a key and a combo");
    }

    // ---- writing them ----------------------------------------------------------------------------------------------
    {
        auto b = defaults();
        binding(b, "chat")->key = kPageUp;
        binding(b, "players")->key = kY;
        const auto keys = write_keys_cfg(b, "");
        check(get_line(keys, "chat") == std::optional<std::string>("33") && get_line(keys, "players") == std::optional<std::string>("89") &&
                  keys.find("chat = ") == std::string::npos,
              "keys.cfg written as the client parses it (no spaces)");
        binding(b, "push_to_talk")->key = 0x05;
        binding(b, "push_to_talk")->pad = 0x0100;
        const auto voice = write_voice_cfg(b, "mode=open\ninput_device=abc\n");
        check(voice == "mode=open\ninput_device=abc\nptt_key=5\nptt_pad=256\nptt_ps_mic=0\nradio_key=188\n", "voice.cfg: only the keys' lines change");
        // The radio key (0.2.49): comma, another key, none; nonsense and an older file are the default.
        for (const auto& [text, key] : {std::pair{"mode=open\n", 0xBCu}, {"radio_key=66\n", 0x42u}, {"radio_key=0\n", 0u}, {"radio_key=no\n", 0xBCu}, {"radio_key=999\n", 0xBCu}}) {
            auto r = defaults();
            read_voice_cfg(r, text);
            check(binding(r, "radio")->key == key, text);
            check(get_line(write_voice_cfg(r, text), "radio_key") == std::to_string(key), "and written back");
        }
        std::string whyRadio;
        check(key_allowed(*find("radio"), 0, &whyRadio) && !key_allowed(*find("radio"), 'W', &whyRadio) && key_owner(defaults(), "push_to_talk", 0xBC, false),
              "the radio may have no key, no walking key, and its key is taken");
        binding(b, "noclip")->key = 0;
        binding(b, "waypoint")->key = 'G';
        binding(b, "menu")->pad = 0x0102;
        const auto ini = write_menu_ini(b, "language=en-US\nmenu_key=F8\n");
        check(get_line(ini, "language") == std::optional<std::string>("en-US"), "settings.ini keeps the menu's own lines");
        check(get_line(ini, "menu_key") == std::optional<std::string>("auto") && get_line(ini, "noclip_key") == std::optional<std::string>("none") &&
                  get_line(ini, "waypoint_key") == std::optional<std::string>("G") && get_line(ini, "spooner_key") == std::optional<std::string>("auto") &&
                  get_line(ini, "ghost_key") == std::optional<std::string>("auto"),
              "settings.ini keys: defaults as auto (as the menu writes them), none, names");
        check(get_line(ini, "menu_pad") == std::optional<std::string>("LB+Down") && get_line(ini, "noclip_pad") == std::optional<std::string>("none"),
              "settings.ini pads");
        auto again = defaults();
        read_menu_ini(again, ini);
        check(binding(again, "waypoint")->key == 'G' && binding(again, "noclip")->key == 0 && binding(again, "menu")->pad == 0x0102,
              "written settings read back the same");
    }

    // ---- which keys ------------------------------------------------------------------------------------------------------
    {
        std::string why;
        check(key_allowed(*find("chat"), kPageUp, nullptr) && !key_allowed(*find("chat"), 'T', &why) && !why.empty(), "chat: Y or Page Up only");
        check(!key_allowed(*find("chat"), 0, nullptr), "chat needs a key");
        check(key_allowed(*find("push_to_talk"), 0x05, nullptr) && key_allowed(*find("push_to_talk"), 0x14, nullptr), "push to talk: mouse 4, Caps Lock");
        check(!key_allowed(*find("push_to_talk"), 0x1B, nullptr) && !key_allowed(*find("push_to_talk"), 0x72, nullptr), "push to talk: not Esc or F3");
        check(!key_allowed(*find("push_to_talk"), 'E', &why) && why.find("Interact") != std::string::npos, "E is Interact");
        check(key_allowed(*find("menu"), kF8, nullptr) && key_allowed(*find("noclip"), 'G', nullptr), "menu keys");
        check(!key_allowed(*find("noclip"), 'W', nullptr) && !key_allowed(*find("noclip"), 0x25, nullptr) && !key_allowed(*find("noclip"), 0x78, nullptr),
              "menu hotkeys: not W, arrows or the host's F9");
        check(key_allowed(*find("noclip"), 0, nullptr) && !key_allowed(*find("menu"), 0, nullptr), "hotkeys may have no key; the menu may not");
        check(pad_allowed(*find("push_to_talk"), 0x1000, nullptr) && !pad_allowed(*find("push_to_talk"), 0x0400, nullptr), "push to talk: one button; not LT");
        check(!pad_allowed(*find("noclip"), 0x1000, nullptr) && pad_allowed(*find("noclip"), 0x3000, nullptr), "menu combos: two buttons");
        check(!pad_allowed(*find("noclip"), kPadRB | kPadRight, nullptr), "RB+Right is ViceMenu's");
        check(!pad_allowed(*find("chat"), 0x1000, nullptr), "chat has no controller binding");
    }

    // ---- conflicts and swaps -----------------------------------------------------------------------------------------
    {
        auto b = defaults();
        check(conflicts(b).empty(), "the defaults don't clash");
        binding(b, "waypoint")->key = kF11;
        auto c = conflicts(b);
        check(c.size() == 1 && c[0].a == "noclip" && c[0].b == "waypoint" && !c[0].pad, "one key twice is a conflict");
        b = defaults();
        binding(b, "push_to_talk")->pad = kPadRB;
        check(conflicts(b).size() == 1 && conflicts(b)[0].pad, "a push-to-talk button inside the menu's combo clashes");

        b = defaults();
        std::string why;
        const Action* owner = nullptr;
        check(!assign(b, *find("chat"), kPageUp, false, false, &why, &owner) && owner && std::string(owner->id) == "players", "taken: refused, owner named");
        check(binding(b, "chat")->key == kY, "a refused change changes nothing");
        check(assign(b, *find("chat"), kPageUp, false, true, &why) && binding(b, "chat")->key == kPageUp && binding(b, "players")->key == kY,
              "swap: chat and the player list trade keys");
        check(assign(b, *find("noclip"), kF12, false, true, &why) && binding(b, "noclip")->key == kF12 && binding(b, "first_person")->key == kF11,
              "swap: two menu hotkeys trade keys");
        check(assign(b, *find("waypoint"), kHome, false, true, &why) && binding(b, "waypoint")->key == kHome && binding(b, "spooner")->key == 0,
              "swap from no key: the other one is left with none");
        check(!assign(b, *find("noclip"), kY, false, true, &why) && binding(b, "noclip")->key == kF12 && binding(b, "players")->key == kY,
              "swap: the player list can't take F12 and needs a key, so noclip can't take Y");
        check(!assign(b, *find("noclip"), 'W', false, false, &why) && !why.empty(), "a key the action may not use");
        check(assign(b, *find("noclip"), 0x3000, true, false, &why) && binding(b, "noclip")->pad == 0x3000, "a pad combo set");
        check(!assign(b, *find("first_person"), 0x3000, true, false, &why, &owner) && owner && std::string(owner->id) == "noclip", "a taken combo");
        check(assign(b, *find("noclip"), 0, false, false, &why) && binding(b, "noclip")->key == 0, "a hotkey cleared");
    }

    // ---- the DualSense mic button (push to talk only) -------------------------------------------------------------
    {
        auto b = defaults();
        check(!binding(b, "push_to_talk")->ps_mic, "the PS mic button is off by default");
        read_voice_cfg(b, "ptt_key=78\nptt_pad=256\nptt_ps_mic=1\n");
        check(binding(b, "push_to_talk")->ps_mic && binding(b, "push_to_talk")->pad == 0x0100, "voice.cfg ptt_ps_mic=1 read beside a combination");
        check(controller_name(*binding(b, "push_to_talk")) == "LB / PS Mic button", "both shown");
        auto off = defaults();
        read_voice_cfg(off, "ptt_ps_mic=yes\n");
        check(!binding(off, "push_to_talk")->ps_mic, "only 1 turns it on (as the client reads it)");
        read_voice_cfg(off, "mode=open\n");
        check(!binding(off, "push_to_talk")->ps_mic, "a voice.cfg from before 0.2.43: off");

        std::string why;
        b = defaults();
        binding(b, "push_to_talk")->pad = 0x1000;
        check(assign_ps_mic(b, *find("push_to_talk"), true, &why) && binding(b, "push_to_talk")->ps_mic && binding(b, "push_to_talk")->pad == 0,
              "binding the mic button takes the place of the combination");
        check(controller_name(*binding(b, "push_to_talk")) == "PS Mic button", "the label players see");
        check(conflicts(b).empty() && !key_owner(b, "menu", 0, true), "the mic button clashes with nothing");
        const auto voice = write_voice_cfg(b, "# SixM voice settings\nmode=push_to_talk\nptt_ps_mic=0\ninput_volume=100\n");
        check(voice == "# SixM voice settings\nmode=push_to_talk\nptt_ps_mic=1\ninput_volume=100\nptt_key=78\nptt_pad=0\nradio_key=188\n",
              "voice.cfg: ptt_ps_mic=1 written in place, the client's other lines kept");
        auto again = defaults();
        read_voice_cfg(again, voice);
        check(binding(again, "push_to_talk")->ps_mic && binding(again, "push_to_talk")->pad == 0, "written and read back");
        check(assign(b, *find("push_to_talk"), 0x0300, true, false, &why) && !binding(b, "push_to_talk")->ps_mic &&
                  binding(b, "push_to_talk")->pad == 0x0300,
              "a combination takes the place of the mic button");
        check(assign_ps_mic(b, *find("push_to_talk"), true, &why) && assign(b, *find("push_to_talk"), 0, true, false, &why) &&
                  !binding(b, "push_to_talk")->ps_mic && binding(b, "push_to_talk")->pad == 0,
              "clearing the controller binding clears the mic button");
        check(!assign_ps_mic(b, *find("menu"), true, &why) && !why.empty() && !binding(b, "menu")->ps_mic, "SixM Menu hotkeys can't use it");
        check(!assign_ps_mic(b, *find("chat"), true, nullptr), "nor can chat");
        assign_ps_mic(b, *find("push_to_talk"), true, &why);
        for (const auto& d : defaults())
            if (d.id == "push_to_talk") *binding(b, d.id) = d;
        check(!binding(b, "push_to_talk")->ps_mic, "a reset clears it");
    }

    if (failures) return 1;
    std::printf("controls: all checks passed\n");
    return 0;
}
