#pragma once

#include <cstdint>
#include <string>

namespace drop {

constexpr uint64_t kForceKeepArmTimeoutMs = 4500;

enum class ForceKeepStep {
    Armed,
    NeedsConsentDialog,
};

struct ForceKeepGuard {
    bool armed = false;
    uint64_t armedAtMs = 0;

    void Reset() {
        armed = false;
        armedAtMs = 0;
    }

    bool IsExpired(uint64_t nowMs) const {
        return armed && (nowMs >= armedAtMs + kForceKeepArmTimeoutMs);
    }

    bool SyncExpiry(uint64_t nowMs) {
        if (IsExpired(nowMs)) {
            Reset();
            return true;
        }
        return false;
    }

    ForceKeepStep OnClick(uint64_t nowMs) {
        SyncExpiry(nowMs);
        if (!armed) {
            armed = true;
            armedAtMs = nowMs;
            return ForceKeepStep::Armed;
        }
        return ForceKeepStep::NeedsConsentDialog;
    }
};

inline std::wstring BuildForceKeepConsentMessage(const std::wstring& reason) {
    std::wstring detail = reason.empty() ? L"Verification check flagged this file." : reason;
    return L"This file was flagged during verification:\r\n\r\n" + detail +
           L"\r\n\r\nDo you want to keep this file anyway?\r\n"
           L"Only proceed if you explicitly trust the source. By selecting Yes, "
           L"you accept sole responsibility for any risk to your device or data.";
}

} // namespace drop
