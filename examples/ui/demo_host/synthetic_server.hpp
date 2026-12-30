// Synthetic authoritative backend for the demo interfaces. It stands in for the MSix
// server (transport + scripting + economy) that will own this state in a real game: the
// UI only asks, this class decides. All data is invented.
#pragma once

#include "msix/ui/msix_ui.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <random>
#include <string>
#include <vector>

namespace demo {

/// One page of a list, as SixM's bounded UI replies send them :
/// params null or {cursor?, limit? 1-50}. On success `page` holds the entries and `meta`
/// {total, revision, next_cursor}; otherwise error_code is invalid_params or cursor_expired.
/// The revision is a hash of the entries, so a cursor from a list that has since changed is refused.
bool paginate(const msix::ui::json::Value& all, const msix::ui::json::Value& params, msix::ui::json::Value& page,
              msix::ui::json::Value& meta, std::string& error_code, std::string& message);

struct Item {
    std::string id;
    std::string name;
    std::string category;
    int quantity = 0;
    double weight = 0;   // kg per unit
    bool usable = false;
};

struct Vehicle {
    std::string model;
    std::string name;
    std::string vehicle_class;
    std::int64_t price = 0;
    int stock = 0;
    int top_speed = 0;   // km/h
    int seats = 0;
};

struct OwnedVehicle {
    std::string model;
    std::string plate;
};

struct Transaction {
    std::int64_t id = 0;
    std::string kind;    // deposit, withdraw, transfer_out, purchase
    std::int64_t amount = 0;
    std::string detail;
};

struct Character {
    bool created = false;
    std::string first_name;
    std::string last_name;
    std::string date_of_birth;
    std::string model;
    int hair = 0;
    std::string hair_color;
    std::string job = "unemployed";
};


// ---- gameplay mocks (the server's contracts; synthetic_gameplay.cpp) -----------------

struct MockCharacter {
    std::string id;       // UUID string
    std::string name;
    msix::ui::json::Value appearance;
    msix::ui::json::Value metadata;
    bool retired = false;
    std::map<std::string, msix::ui::json::Value> outfits;  // name -> {clothing?, accessories?}
    std::map<std::string, msix::ui::json::Value> profiles; // mock-only: name -> whole appearance
};

struct MockGrant {
    std::string level;    // guest, resident, manager
    std::int64_t expires_at = 0; // Unix milliseconds; 0 = never
    std::string granted_by;      // character id
};

struct MockProperty {
    std::string id, kind, name, interior_id, instance_mode;
    std::int64_t price = 0;        // minor units
    std::int64_t rent_price = 0;   // minor units per period; 0 = not for rent
    std::int64_t rent_period_s = 0;
    int resale_percent = 0;
    int storage_slots = 0;
    std::string owner;             // character id; empty = available
    std::string tenant;
    std::int64_t paid = 0;         // what the current owner paid (minor units)
    std::int64_t rented_until = 0;
    std::map<std::string, MockGrant> grants; // character id -> grant
};

class SyntheticServer {
public:
    explicit SyntheticServer(msix::ui::Host& host);

    /// Registers every demo method with the host. Returns false if any registration failed.
    bool register_methods();
    /// Called about once a second: advances the simulated world and pushes HUD state.
    void tick();
    /// Shows a dialog through the notifications interface.
    /// Shows a dialog through the notifications interface; returns how many views received
    /// it (0: no page is subscribed yet, and the dialog is discarded).
    std::size_t show_dialog(const std::string& title, const std::string& text, std::vector<std::string> buttons);
    void notify(const std::string& kind, const std::string& title, const std::string& text);

    std::int64_t cash() const { return cash_; }
    std::int64_t bank() const { return bank_; }
    const Character& character() const { return character_; }
    const std::vector<OwnedVehicle>& owned() const { return owned_; }
    std::string last_dialog_choice() const { return last_dialog_choice_; }
    /// Called when a dialog opens (true) or the last one closes (false).
    std::function<void(bool)> on_dialogs_changed;

    // Script runtime stand-in: functions exposed to pages through msix.script.call().
    msix::ui::json::Value script_call(const std::string& function, const msix::ui::json::Value& args,
                                      std::string& error_code);

private:
    void wallet_changed();
    msix::ui::json::Value wallet() const;
    msix::ui::json::Value inventory_json() const;
    msix::ui::json::Value inventory_page(const msix::ui::json::Value& params, std::string& error_code, std::string& message) const;
    msix::ui::json::Value first_inventory_page() const {
        std::string code, message;
        return inventory_page(msix::ui::json::Value(), code, message);
    }
    msix::ui::json::Value payees_json() const; // sorted by name
    double carried_weight() const;
    void record(const std::string& kind, std::int64_t amount, const std::string& detail);

    msix::ui::Host& host_;
    std::int64_t cash_ = 2500;
    std::int64_t bank_ = 48000;
    int health_ = 72;
    int armor_ = 15;
    double capacity_kg_ = 30;
    std::vector<Item> items_;
    std::vector<Vehicle> catalog_;
    std::vector<OwnedVehicle> owned_;
    std::vector<Transaction> transactions_;
    std::int64_t next_tx_ = 1;
    Character character_;
    std::map<std::string, std::string> payees_; // id -> display name
    std::map<std::int64_t, std::vector<std::string>> open_dialogs_;
    std::int64_t next_dialog_ = 1;
    std::string last_dialog_choice_;
    int minutes_ = 8 * 60 + 30;
    double heading_ = 0;
    std::mt19937 rng_{12345};
    // Gameplay mocks: character service, outfits and properties (synthetic_gameplay.cpp).
    // Returns true and fills `result` / `error_code` if `function` is a gameplay function.
    bool gameplay_call(const std::string& function, const msix::ui::json::Value& args, msix::ui::json::Value& result,
                       std::string& error_code);
    void init_gameplay();
    msix::ui::json::Value capabilities_json() const;
    std::string validate_appearance(const msix::ui::json::Value& a) const;
    msix::ui::json::Value character_json(const MockCharacter& c) const;
    msix::ui::json::Value property_json(const MockProperty& p) const;
    std::string access_level(const MockProperty& p, const std::string& character) const;
    MockCharacter* find_character(const std::string& id);
    MockProperty* find_property(const std::string& id);
    bool charge(const std::string& payment, std::int64_t minor, std::string& error_code, std::string& message);
    void gameplay_event(const std::string& name, msix::ui::json::Value data);
    std::string new_uuid();

    std::string account_id_;
    std::vector<MockCharacter> characters_;
    std::string selected_character_;
    std::vector<MockProperty> properties_;
    std::map<std::string, std::string> directory_; // other synthetic characters: id -> name
    std::map<std::string, msix::ui::json::Value> idempotent_; // request_key -> result
    std::int64_t clock_s_ = 0; // server time (unix seconds), refreshed on every call
};

} // namespace demo
