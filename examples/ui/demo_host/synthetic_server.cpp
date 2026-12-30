#include "synthetic_server.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace demo {

using msix::ui::BridgeError;
using msix::ui::MethodOptions;
using msix::ui::RequestInfo;
using msix::ui::Responder;
using msix::ui::Schema;
using msix::ui::json::Value;

namespace {

Value obj(std::initializer_list<msix::ui::json::Member> m) { return Value::object(m); }

MethodOptions schema(const char* text) {
    MethodOptions o;
    o.params = Schema::compile_text(text).value();
    return o;
}

// Null cursor or limit means "absent", as in SixM.
const char* kPageParams = R"({"type":["null","object"],"additionalProperties":false,
    "properties":{"cursor":{"type":["string","null"],"maxLength":40},"limit":{"type":["integer","null"],"minimum":1,"maximum":50}}})";

} // namespace

// Mirrors SixM's server/ui_pages.cpp (7d3a19f): cursor "<16 hex revision>.<offset>", the offset
// in plain digits without a leading zero; a malformed cursor is invalid_params; a cursor from
// another revision, or an offset of 0 or past the end, is cursor_expired.
bool paginate(const Value& all, const Value& params, Value& page, Value& meta, std::string& error_code, std::string& message) {
    const auto& list = all.as_array();
    std::uint64_t hash = 1469598103934665603ull; // FNV-1a over the serialized entries
    for (const char c : msix::ui::json::serialize(all)) {
        hash ^= static_cast<unsigned char>(c);
        hash *= 1099511628211ull;
    }
    char rev[17];
    std::snprintf(rev, sizeof rev, "%016llx", static_cast<unsigned long long>(hash));
    std::size_t begin = 0;
    std::size_t limit = 50;
    if (params.is_object()) {
        if (const Value* l = params.find("limit"); l && !l->is_null()) {
            if (!l->is_integer() || l->as_int() < 1 || l->as_int() > 50) {
                error_code = "invalid_params";
                message = "limit must be a whole number from 1 to 50";
                return false;
            }
            limit = static_cast<std::size_t>(l->as_int());
        }
        if (const Value* c = params.find("cursor"); c && !c->is_null()) {
            const std::string s = c->is_string() ? c->as_string() : std::string();
            const auto dot = s.find('.');
            bool ok = s.size() <= 40 && dot == 16 && dot + 1 < s.size();
            for (std::size_t i = 0; ok && i < dot; ++i) ok = (s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f');
            if (ok) {
                const char *first = s.data() + dot + 1, *last = s.data() + s.size();
                const auto r = std::from_chars(first, last, begin);
                ok = r.ec == std::errc{} && r.ptr == last && (*first != '0' || last - first == 1);
            }
            if (!ok) {
                error_code = "invalid_params";
                message = "cursor must be a next_cursor value from this list";
                return false;
            }
            if (s.compare(0, dot, rev) != 0 || begin == 0 || begin >= list.size()) {
                error_code = "cursor_expired";
                message = "the list changed; start again from the first page";
                return false;
            }
        }
    }
    const std::size_t end = std::min(list.size(), begin + limit);
    page = Value::array();
    for (std::size_t i = begin; i < end; ++i) page.push(list[i]);
    meta = obj({{"total", static_cast<std::int64_t>(list.size())},
                {"revision", std::string(rev)},
                {"next_cursor", end < list.size() ? Value(std::string(rev) + "." + std::to_string(end)) : Value()}});
    return true;
}

SyntheticServer::SyntheticServer(msix::ui::Host& host) : host_(host) {
    items_ = {
        {"medkit", "Medical kit", "health", 3, 0.8, true},
        {"bandage", "Bandage", "health", 6, 0.1, true},
        {"water", "Bottle of water", "food", 4, 0.5, true},
        {"sandwich", "Sandwich", "food", 2, 0.3, true},
        {"phone", "Phone", "tools", 1, 0.2, false},
        {"lockpick", "Lockpick", "tools", 5, 0.05, false},
        {"repair_kit", "Repair kit", "tools", 1, 2.5, true},
        {"scrap", "Scrap metal", "materials", 12, 0.6, false},
    };
    catalog_ = {
        {"strata", "Strata GT", "Muscle", 18500, 3, 228, 2},
        {"pip", "Pip", "Compact", 6200, 8, 152, 2},
        {"ridgeback", "Ridgeback LE", "SUV", 42000, 2, 196, 4},
        {"courier_van", "Courier Van", "Van", 26500, 4, 160, 2},
        {"halcyon", "Halcyon S2", "Sports", 98000, 1, 286, 2},
        {"zip50", "Zip 50", "Scooter", 1800, 12, 96, 1},
    };
    payees_ = {{"p-1041", "Alex Moreno"}, {"p-2287", "Sam Okafor"}, {"p-3310", "Jordan Lee"}};
    init_gameplay();
}

Value SyntheticServer::wallet() const { return obj({{"cash", cash_}, {"bank", bank_}}); }

void SyntheticServer::wallet_changed() { (void)host_.emit("wallet.changed", wallet()); }

double SyntheticServer::carried_weight() const {
    double w = 0;
    for (const auto& i : items_) w += i.weight * i.quantity;
    return w;
}

Value SyntheticServer::inventory_json() const {
    Value items = Value::array();
    for (const auto& i : items_) {
        if (i.quantity <= 0) continue;
        items.push(obj({{"id", i.id},
                        {"name", i.name},
                        {"category", i.category},
                        {"quantity", i.quantity},
                        {"weight", i.weight},
                        {"usable", i.usable}}));
    }
    return obj({{"items", std::move(items)},
                {"weight", std::round(carried_weight() * 100) / 100},
                {"capacity", capacity_kg_}});
}

Value SyntheticServer::payees_json() const {
    std::vector<std::pair<std::string, std::string>> by_name;
    for (const auto& [id, name] : payees_) by_name.emplace_back(name, id);
    std::sort(by_name.begin(), by_name.end());
    Value list = Value::array();
    for (const auto& [name, id] : by_name) list.push(obj({{"id", id}, {"name", name}}));
    return list;
}

Value SyntheticServer::inventory_page(const Value& params, std::string& error_code, std::string& message) const {
    Value inv = inventory_json(), page, meta;
    if (!paginate(*inv.find("items"), params, page, meta, error_code, message)) return Value();
    inv.set("items", std::move(page));
    for (const char* k : {"total", "revision", "next_cursor"}) inv.set(k, *meta.find(k));
    return inv;
}

void SyntheticServer::record(const std::string& kind, std::int64_t amount, const std::string& detail) {
    transactions_.push_back(Transaction{next_tx_++, kind, amount, detail});
    if (transactions_.size() > 50) transactions_.erase(transactions_.begin());
}

void SyntheticServer::notify(const std::string& kind, const std::string& title, const std::string& text) {
    (void)host_.emit("notify.push", obj({{"kind", kind}, {"title", title}, {"text", text}}));
}

std::size_t SyntheticServer::show_dialog(const std::string& title, const std::string& text, std::vector<std::string> buttons) {
    const std::int64_t id = next_dialog_++;
    Value b = Value::array();
    for (const auto& s : buttons) b.push(s);
    open_dialogs_[id] = std::move(buttons);
    const auto n = host_.emit("dialog.show", obj({{"id", id}, {"title", title}, {"text", text}, {"buttons", std::move(b)}}));
    if (!n || n.value() == 0) {
        open_dialogs_.erase(id); // nobody can answer it
        return 0;
    }
    if (on_dialogs_changed) on_dialogs_changed(true);
    return n.value();
}

bool SyntheticServer::register_methods() {
    bool ok = true;
    auto reg = [&](const char* name, MethodOptions o, msix::ui::MethodHandler h) {
        auto r = host_.register_method(name, std::move(o), std::move(h));
        ok = ok && r.ok();
    };
    auto none = MethodOptions{};

    // ---- wallet / HUD ----------------------------------------------------------------
    reg("wallet.get", none, [this](const RequestInfo&, const Value&, Responder r) { r.resolve(wallet()); });
    reg("hud.snapshot", none, [this](const RequestInfo&, const Value&, Responder r) {
        r.resolve(obj({{"health", health_}, {"armor", armor_}, {"cash", cash_}, {"bank", bank_},
                       {"job", character_.job}}));
    });

    // ---- inventory ---------------------------------------------------------------------
    reg("inventory.list", schema(kPageParams), [this](const RequestInfo&, const Value& p, Responder r) {
        std::string code, message;
        Value page = inventory_page(p, code, message);
        if (!code.empty()) return void(r.reject(code, message));
        r.resolve(std::move(page));
    });
    reg("inventory.use", schema(R"({"type":"object","required":["item"],"additionalProperties":false,
            "properties":{"item":{"type":"string","minLength":1,"maxLength":32}}})"),
        [this](const RequestInfo&, const Value& p, Responder r) {
            const std::string id = p.get_string("item");
            auto it = std::find_if(items_.begin(), items_.end(), [&](const Item& i) { return i.id == id; });
            if (it == items_.end() || it->quantity <= 0) return void(r.reject("not_in_inventory", "you do not have that item"));
            if (!it->usable) return void(r.reject("not_usable", it->name + " cannot be used"));
            std::string effect;
            if (it->category == "health") {
                if (health_ >= 100) return void(r.reject("not_needed", "health is already full"));
                const int heal = id == "medkit" ? 50 : 15;
                health_ = std::min(100, health_ + heal);
                effect = "+" + std::to_string(heal) + " health";
            } else if (it->category == "food") {
                health_ = std::min(100, health_ + 5);
                effect = "+5 health";
            } else {
                effect = "vehicle repaired";
            }
            --it->quantity;
            (void)host_.emit("inventory.changed", first_inventory_page());
            r.resolve(obj({{"effect", effect}, {"health", health_}}));
        });
    reg("inventory.drop", schema(R"({"type":"object","required":["item","quantity"],"additionalProperties":false,
            "properties":{"item":{"type":"string","minLength":1,"maxLength":32},
                          "quantity":{"type":"integer","minimum":1,"maximum":1000}}})"),
        [this](const RequestInfo&, const Value& p, Responder r) {
            const std::string id = p.get_string("item");
            const int q = static_cast<int>(p.get_int("quantity"));
            auto it = std::find_if(items_.begin(), items_.end(), [&](const Item& i) { return i.id == id; });
            if (it == items_.end() || it->quantity < q) return void(r.reject("not_enough", "you do not have that many"));
            it->quantity -= q;
            (void)host_.emit("inventory.changed", first_inventory_page());
            r.resolve(first_inventory_page());
        });

    // ---- bank --------------------------------------------------------------------------
    reg("bank.summary", none, [this](const RequestInfo&, const Value&, Responder r) {
        Value tx = Value::array();
        for (auto it = transactions_.rbegin(); it != transactions_.rend(); ++it)
            tx.push(obj({{"id", it->id}, {"kind", it->kind}, {"amount", it->amount}, {"detail", it->detail}}));
        Value page, meta;
        std::string code, message;
        (void)paginate(payees_json(), Value(), page, meta, code, message);
        r.resolve(obj({{"cash", cash_}, {"bank", bank_}, {"transactions", std::move(tx)}, {"payees", std::move(page)},
                       {"payees_total", *meta.find("total")}, {"payees_revision", *meta.find("revision")},
                       {"payees_next_cursor", *meta.find("next_cursor")}}));
    });
    reg("bank.payees", schema(kPageParams), [this](const RequestInfo&, const Value& p, Responder r) {
        Value page, meta;
        std::string code, message;
        if (!paginate(payees_json(), p, page, meta, code, message)) return void(r.reject(code, message));
        meta.set("payees", std::move(page));
        r.resolve(std::move(meta));
    });
    const char* amount_schema = R"({"type":"object","required":["amount"],"additionalProperties":false,
        "properties":{"amount":{"type":"integer","minimum":1,"maximum":10000000}}})";
    reg("bank.deposit", schema(amount_schema), [this](const RequestInfo&, const Value& p, Responder r) {
        const std::int64_t a = p.get_int("amount");
        if (a > cash_) return void(r.reject("insufficient_funds", "not enough cash", obj({{"cash", cash_}})));
        cash_ -= a;
        bank_ += a;
        record("deposit", a, "Cash deposit");
        wallet_changed();
        r.resolve(wallet());
    });
    reg("bank.withdraw", schema(amount_schema), [this](const RequestInfo&, const Value& p, Responder r) {
        const std::int64_t a = p.get_int("amount");
        if (a > bank_) return void(r.reject("insufficient_funds", "not enough money in the account", obj({{"bank", bank_}})));
        if (a > 10000) return void(r.reject("limit_exceeded", "the cash machine limit is 10000"));
        bank_ -= a;
        cash_ += a;
        record("withdraw", a, "Cash withdrawal");
        wallet_changed();
        r.resolve(wallet());
    });
    reg("bank.transfer", schema(R"({"type":"object","required":["to","amount"],"additionalProperties":false,
            "properties":{"to":{"type":"string","minLength":1,"maxLength":16},
                          "amount":{"type":"integer","minimum":1,"maximum":10000000},
                          "reference":{"type":"string","maxLength":60}}})"),
        [this](const RequestInfo&, const Value& p, Responder r) {
            const auto payee = payees_.find(p.get_string("to"));
            if (payee == payees_.end()) return void(r.reject("unknown_payee", "no such account"));
            const std::int64_t a = p.get_int("amount");
            if (a > bank_) return void(r.reject("insufficient_funds", "not enough money in the account", obj({{"bank", bank_}})));
            // A synthetic server-side delay, as a real transfer would have.
            bank_ -= a;
            record("transfer_out", a, "To " + payee->second + (p.get_string("reference").empty() ? "" : ": " + p.get_string("reference")));
            wallet_changed();
            r.resolve(obj({{"bank", bank_}, {"to", payee->second}}));
        });

    // ---- dealership ----------------------------------------------------------------------
    reg("dealership.catalog", none, [this](const RequestInfo&, const Value&, Responder r) {
        Value list = Value::array();
        for (const auto& v : catalog_) {
            const bool owned = std::any_of(owned_.begin(), owned_.end(), [&](const OwnedVehicle& o) { return o.model == v.model; });
            list.push(obj({{"model", v.model}, {"name", v.name}, {"class", v.vehicle_class}, {"price", v.price},
                           {"stock", v.stock}, {"topSpeed", v.top_speed}, {"seats", v.seats}, {"owned", owned}}));
        }
        r.resolve(obj({{"vehicles", std::move(list)}, {"wallet", wallet()}}));
    });
    reg("dealership.purchase", schema(R"({"type":"object","required":["model","payment"],"additionalProperties":false,
            "properties":{"model":{"type":"string","minLength":1,"maxLength":32},
                          "payment":{"enum":["cash","bank"]}}})"),
        [this](const RequestInfo&, const Value& p, Responder r) {
            const std::string model = p.get_string("model");
            auto v = std::find_if(catalog_.begin(), catalog_.end(), [&](const Vehicle& x) { return x.model == model; });
            if (v == catalog_.end()) return void(r.reject("unknown_model", "that vehicle is not sold here"));
            if (std::any_of(owned_.begin(), owned_.end(), [&](const OwnedVehicle& o) { return o.model == model; }))
                return void(r.reject("already_owned", "you already own a " + v->name));
            if (v->stock <= 0) return void(r.reject("out_of_stock", v->name + " is out of stock"));
            std::int64_t& pay = p.get_string("payment") == "cash" ? cash_ : bank_;
            if (pay < v->price)
                return void(r.reject("insufficient_funds", "you cannot afford the " + v->name,
                                     obj({{"price", v->price}, {"available", pay}})));
            pay -= v->price;
            --v->stock;
            char plate[16];
            std::snprintf(plate, sizeof plate, "MSX %03u", static_cast<unsigned>(rng_() % 1000));
            owned_.push_back(OwnedVehicle{v->model, plate});
            record("purchase", v->price, v->name + " (" + plate + ")");
            wallet_changed();
            (void)host_.emit("dealership.stock", obj({{"model", v->model}, {"stock", v->stock}}));
            notify("success", "Vehicle purchased", v->name + " is waiting outside. Plate " + std::string(plate) + ".");
            r.resolve(obj({{"model", v->model}, {"plate", plate}, {"charged", v->price},
                           {"payment", p.get_string("payment")}, {"wallet", wallet()}}));
        });

    // ---- dialogs ---------------------------------------------------------------------------
    reg("dialog.respond", schema(R"({"type":"object","required":["id","choice"],"additionalProperties":false,
            "properties":{"id":{"type":"integer","minimum":1},"choice":{"type":"string","maxLength":32}}})"),
        [this](const RequestInfo&, const Value& p, Responder r) {
            const auto it = open_dialogs_.find(p.get_int("id"));
            if (it == open_dialogs_.end()) return void(r.reject("unknown_dialog", "that dialog is not open"));
            const std::string choice = p.get_string("choice");
            if (std::find(it->second.begin(), it->second.end(), choice) == it->second.end())
                return void(r.reject("invalid_choice", "not one of the dialog's buttons"));
            open_dialogs_.erase(it);
            if (open_dialogs_.empty() && on_dialogs_changed) on_dialogs_changed(false);
            last_dialog_choice_ = choice;
            notify("info", "Dialog", "You chose \"" + choice + "\".");
            r.resolve(obj({{"accepted", true}}));
        });
    return ok;
}

Value SyntheticServer::script_call(const std::string& function, const Value& args, std::string& error_code) {
    if (Value result; gameplay_call(function, args, result, error_code)) return result;
    if (function == "jobs.list") {
        return Value::array({obj({{"id", "taxi"}, {"name", "Taxi driver"}, {"pay", 120}}),
                             obj({{"id", "mechanic"}, {"name", "Mechanic"}, {"pay", 150}}),
                             obj({{"id", "courier"}, {"name", "Courier"}, {"pay", 95}})});
    }
    if (function == "jobs.join") {
        const auto& a = args.as_array();
        if (a.empty() || !a[0].is_string()) {
            error_code = "invalid_job";
            return "a job id is required";
        }
        const std::string job = a[0].as_string();
        if (job != "taxi" && job != "mechanic" && job != "courier") {
            error_code = "invalid_job";
            return "no such job";
        }
        if (!character_.created) {
            error_code = "no_character";
            return "create a character first";
        }
        character_.job = job;
        (void)host_.emit_script_event("jobs.changed", obj({{"job", job}}));
        return obj({{"job", job}});
    }
    error_code = "unknown_function";
    return "no such script function";
}

void SyntheticServer::tick() {
    minutes_ = (minutes_ + 1) % (24 * 60);
    heading_ = std::fmod(heading_ + 7.5, 360.0);
    static const char* streets[] = {"Harbor St", "Linden Ave", "Quarry Rd", "Orchard Blvd", "Route 9"};
    char clock[8];
    std::snprintf(clock, sizeof clock, "%02d:%02d", minutes_ / 60, minutes_ % 60);
    (void)host_.emit("hud.status", obj({{"health", health_},
                                        {"armor", armor_},
                                        {"cash", cash_},
                                        {"bank", bank_},
                                        {"time", clock},
                                        {"heading", heading_},
                                        {"street", streets[(minutes_ / 3) % 5]},
                                        {"job", character_.job}}));
}

} // namespace demo
