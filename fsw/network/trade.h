#pragma once
#include "network/control_history.h"
#include "network/file_window.h"

#include <string>
#include <string_view>
#include <vector>

namespace fsw::coop {
// CNetTrade (0x22ff98..0x230530) with the file transfer it drives
// (CNetFileTransferSend 0x21e028.., CNetFileTransferRecv 0x21da60..).
// Control messages are CNetHandshake packets (0x1ec bytes) sent through
// the retransmit socket: 0x10 offer (size, name of up to 256 bytes),
// 0x11 cancel (the sender withdraws), 0x12 accept, 0x13 decline. The file
// uses the same Ready / Chunk / Sent / Received packets as the save-point
// transfer (21..24), tagged with the offer's sequence as transfer id.
class Trade {
public:
    using Time = warriorspy::Clock::time_point;
    enum Message : uint8_t { Offer = 0x10, Cancel = 0x11, Accept = 0x12, Decline = 0x13 };
    // +0x1c: 0 idle / failed before the transfer, 1 transferring, 2 done,
    // 3 failed during the transfer.
    enum class Status { Idle, Transferring, Done, Failed };
    // TradeSessionInit 0x1df510 / TradeCompleted take up to 0x20000 bytes;
    // the PC's TradeCompleted (FSW.dll 0x1018ec10: cmp edi, 0x20000) has the
    // same limit. A port replay file that also holds two native snapshots
    // can be larger (up to 0x31000): it is refused as Unable, as the
    // original refuses an oversized file.
    static constexpr size_t maxSize = 0x20000;

    bool offerPending() const { return offered; }  // +0x14 (CNetFacade::IsTradeAvailable)
    bool sending() const { return outgoing; }      // +0x15
    const std::string& offeredName() const { return name; }
    uint32_t offeredSize() const { return size; }
    Status status() const { return state; }
    float progress() const;  // +0x18 (GetProgress 0x21d7b8)

    // InitiateTrade 0x230258. False while another trade runs.
    bool initiate(warriorspy::Socket& socket, std::string data, std::string_view fileName, Time now);
    bool accept(warriorspy::Socket& socket, Time now);   // AcceptTrade 0x22ffd0
    bool decline(warriorspy::Socket& socket, Time now);  // DeclineTrade 0x230108
    bool cancel(warriorspy::Socket& socket, Time now);   // CancelTrade 0x2301b0
    // Process 0x2303a0 plus the file packets and acknowledgements of this
    // trade. False: not a trade packet (the caller passes it on).
    bool receive(warriorspy::Socket& socket, std::string_view packet, Time now);
    void update(warriorspy::Socket& socket, Time now);  // Update 0x230530 and the retransmits
    // The received file once status() is Done (empty for the sender).
    std::string takeReceived();
    void reset();  // Reset 0x230340

private:
    void control(warriorspy::Socket& socket, Message type, Time now, uint32_t value = 0,
                 std::string_view text = {});
    void fillWindow(warriorspy::Socket& socket, Time now);
    void finish(Status result);
    bool offered = false, outgoing = false, receiving = false;
    Status state = Status::Idle;
    std::string name, data, pending;
    uint32_t size = 0, transfer = 0;
    uint16_t sequence = 0x8000;  // apart from the handshake's counter
    size_t offset = 0, got = 0;
    std::vector<bool> chunks;
    ControlHistory controls;
    FileWindow window;
    bool sentSent = false;
    Time retry{}, deadline = Time::max();
};
}
