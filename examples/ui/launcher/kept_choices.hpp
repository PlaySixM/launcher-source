#pragma once
// Choices the page asks once and must still know after a restart, kept in launcher.json. The page's own localStorage
// cannot hold them: WebView2 runs in private with a folder per process that is deleted when SixM closes.
//   settings.stream_never      "Never download server content"
//   settings.save_notice_seen  the "back up your saves" note was dismissed
//   stream_answers             {server id: {approval, answer}}: the remembered answer to a server's content question.
//                              approval names the exact content asked about (stream-consent.js approval()).
// A missing or damaged value is dropped, so the player is asked: nothing here ever turns into a "yes".
#include <msix/ui/json.hpp>
#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace sixm::launcher {

struct KeptChoices {
    struct Answer {
        std::string server, approval, answer;
    };
    static constexpr std::size_t max_answers = 200; // the oldest goes first

    bool stream_never = false;
    bool save_notice_seen = false;
    std::vector<Answer> stream_answers; // oldest first

    static bool valid_answer(std::string_view a) { return a == "all" || a == "required" || a == "none"; }
    // "<64 hex digits of the content digest>.<bytes>.<needed bytes>.<sounds>.<textures>.<models>"
    static bool valid_approval(std::string_view a) {
        if (a.size() < 74 || a.size() > 128) return false;
        for (std::size_t i = 0; i < 64; ++i)
            if (!((a[i] >= '0' && a[i] <= '9') || (a[i] >= 'a' && a[i] <= 'f'))) return false;
        int numbers = 0;
        for (std::size_t i = 64; i < a.size();) {
            if (a[i++] != '.') return false;
            const std::size_t first = i;
            while (i < a.size() && a[i] >= '0' && a[i] <= '9') ++i;
            if (i == first || i - first > 16) return false;
            ++numbers;
        }
        return numbers == 5;
    }
    static bool valid_server(std::string_view id) {
        return !id.empty() && id.size() <= 40 && std::all_of(id.begin(), id.end(), [](char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '_' || c == '.' || c == ':';
        });
    }

    const Answer* answer_for(std::string_view server) const {
        for (const auto& a : stream_answers)
            if (a.server == server) return &a;
        return nullptr;
    }
    bool remember(const std::string& server, const std::string& approval, const std::string& answer) {
        if (!valid_server(server) || !valid_approval(approval) || !valid_answer(answer)) return false;
        forget(server);
        if (stream_answers.size() >= max_answers) stream_answers.erase(stream_answers.begin());
        stream_answers.push_back({server, approval, answer});
        return true;
    }
    void forget(std::string_view server) {
        std::erase_if(stream_answers, [&](const Answer& a) { return a.server == server; });
    }

    // doc: the whole launcher.json.
    void read(const msix::ui::json::Value& doc) {
        *this = {};
        if (const auto* s = doc.find("settings")) {
            stream_never = s->get_bool("stream_never");
            save_notice_seen = s->get_bool("save_notice_seen");
        }
        if (const auto* kept = doc.find("stream_answers"); kept && kept->is_object())
            for (const auto& [server, a] : kept->as_object()) remember(server, a.get_string("approval"), a.get_string("answer"));
    }
    void write_settings(msix::ui::json::Value& settings) const {
        settings.set("stream_never", stream_never);
        settings.set("save_notice_seen", save_notice_seen);
    }
    msix::ui::json::Value answers_json() const {
        auto out = msix::ui::json::Value::object();
        for (const auto& a : stream_answers) out.set(a.server, answer_json(&a));
        return out;
    }
    static msix::ui::json::Value answer_json(const Answer* a) {
        using msix::ui::json::Value;
        return a ? Value::object({{"approval", a->approval}, {"answer", a->answer}}) : Value();
    }
};

} // namespace sixm::launcher
