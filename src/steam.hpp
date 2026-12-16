#pragma once

#include "together.hpp"

namespace together {

// Flat Steamworks entry points already loaded by the game. No SDK runtime is shipped.
struct Steam {
    enum class State { MissingLibrary, MissingExports, NoUser, NoInterfaces, NoTime, NoIdentity, Ready };
    bool connect() noexcept;
    State state() const noexcept { return state_; }
    Party party(Id hall) const noexcept;
    Seconds now() const noexcept;
    enum class ReadResult { Empty, Ok, Malformed, Incompatible, Fault };
    ReadResult readResult() const noexcept { return lastRead_; }
    std::optional<Offer> read(const Party& p) const noexcept;
    bool write(const Party& p, const Wire& message) const noexcept;
    bool request(Id room) const noexcept;
    void clearQuery() const noexcept;
    bool fresh(Id room) const noexcept;
    bool roomFailed(Id room) const noexcept;
    std::string_view field(Id room, const char* key) const noexcept;
private:
    mutable ReadResult lastRead_{};
    State state_{State::MissingLibrary};
    void* mm_{};
    void* utils_{};
    void* user_{};
    Id (*userId_)(void*){};
    Id (*owner_)(void*, Id){};
    int (*count_)(void*, Id){};
    Seconds (*time_)(void*){};
    const char* (*getMember_)(void*, Id, Id, const char*){};
    void (*setMember_)(void*, Id, const char*, const char*){};
    bool (*request_)(void*, Id){};
    const char* (*data_)(void*, Id, const char*){};
};

} // namespace together
