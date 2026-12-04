#pragma once

#include <stdexcept>
#include <string>
#include <utility>

namespace nexus {

/// Error categories used across every subsystem. Keeping the taxonomy in one
/// place lets the cognitive coordinator decide how to react (retry, degrade,
/// abort) without knowing which engine raised the failure.
enum class ErrorCode {
    Ok = 0,
    InvalidArgument,
    NotFound,
    AlreadyExists,
    Contradiction,
    InconsistentState,
    ParseError,
    Unsupported,
    ResourceExhausted,
    Internal,
};

inline const char* to_string(ErrorCode code) noexcept {
    switch (code) {
        case ErrorCode::Ok: return "Ok";
        case ErrorCode::InvalidArgument: return "InvalidArgument";
        case ErrorCode::NotFound: return "NotFound";
        case ErrorCode::AlreadyExists: return "AlreadyExists";
        case ErrorCode::Contradiction: return "Contradiction";
        case ErrorCode::InconsistentState: return "InconsistentState";
        case ErrorCode::ParseError: return "ParseError";
        case ErrorCode::Unsupported: return "Unsupported";
        case ErrorCode::ResourceExhausted: return "ResourceExhausted";
        case ErrorCode::Internal: return "Internal";
    }
    return "Unknown";
}

/// Base exception for the whole system. Carries a code plus a subsystem tag so
/// the coordinator can attribute failures to a specific engine.
class NexusError : public std::runtime_error {
public:
    NexusError(ErrorCode code, std::string subsystem, std::string message)
        : std::runtime_error(std::move(message)),
          code_(code),
          subsystem_(std::move(subsystem)) {}

    [[nodiscard]] ErrorCode code() const noexcept { return code_; }
    [[nodiscard]] const std::string& subsystem() const noexcept { return subsystem_; }

private:
    ErrorCode code_;
    std::string subsystem_;
};

class InvalidArgumentError : public NexusError {
public:
    explicit InvalidArgumentError(std::string subsystem, std::string message)
        : NexusError(ErrorCode::InvalidArgument, std::move(subsystem), std::move(message)) {}
};

class NotFoundError : public NexusError {
public:
    explicit NotFoundError(std::string subsystem, std::string message)
        : NexusError(ErrorCode::NotFound, std::move(subsystem), std::move(message)) {}
};

class ContradictionError : public NexusError {
public:
    explicit ContradictionError(std::string subsystem, std::string message)
        : NexusError(ErrorCode::Contradiction, std::move(subsystem), std::move(message)) {}
};

class ParseError : public NexusError {
public:
    explicit ParseError(std::string subsystem, std::string message)
        : NexusError(ErrorCode::ParseError, std::move(subsystem), std::move(message)) {}
};

}  // namespace nexus
