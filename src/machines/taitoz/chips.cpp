#include <cstdint>
#include "machines/taitoz/chips.h"

namespace vp::taitoz {

void TC0140SYT::reset()
{
    for (auto& v : slavedata_) v = 0;
    for (auto& v : masterdata_) v = 0;
    mainmode_ = submode_ = status_ = 0;
    nmi_enabled_ = nmi_req_ = false;
}

void TC0140SYT::update_nmi()
{
    if (nmi_req_ && nmi_enabled_) {
        if (slave_nmi) slave_nmi();
        nmi_req_ = false;
    }
}

void TC0140SYT::master_comm_w(uint8_t d)
{
    d &= 0x0f;
    switch (mainmode_) {
        case 0: slavedata_[mainmode_++] = d; break;
        case 1:
            slavedata_[mainmode_++] = d;
            status_ |= PORT01_FULL;
            nmi_req_ = true;
            ++commands_seen;
            if (on_command) on_command(uint8_t((slavedata_[1] << 4) | slavedata_[0]));
            if (stub) {
                status_ &= ~PORT01_FULL;
                nmi_req_ = false;
            }
            break;
        case 2: slavedata_[mainmode_++] = d; break;
        case 3:
            slavedata_[mainmode_++] = d;
            status_ |= PORT23_FULL;
            nmi_req_ = true;
            if (stub) {
                status_ &= ~PORT23_FULL;
                nmi_req_ = false;
            }
            break;
        case 4:
            // hi-lo transition resets the sound CPU
            if (slave_reset) slave_reset(d != 0);
            break;
        default: break;
    }
    if (!stub) update_nmi();
}

uint8_t TC0140SYT::master_comm_r()
{
    switch (mainmode_) {
        case 0: return masterdata_[mainmode_++];
        case 1: status_ &= ~PORT01_FULL_MASTER; return masterdata_[mainmode_++];
        case 2: return masterdata_[mainmode_++];
        case 3: status_ &= ~PORT23_FULL_MASTER; return masterdata_[mainmode_++];
        case 4: return status_;
        default: return 0;
    }
}

void TC0140SYT::slave_comm_w(uint8_t d)
{
    d &= 0x0f;
    switch (submode_) {
        case 0: masterdata_[submode_++] = d; break;
        case 1: masterdata_[submode_++] = d; status_ |= PORT01_FULL_MASTER; break;
        case 2: masterdata_[submode_++] = d; break;
        case 3: masterdata_[submode_++] = d; status_ |= PORT23_FULL_MASTER; break;
        case 5: nmi_enabled_ = false; break;
        case 6: nmi_enabled_ = true; break;
        default: break;
    }
    update_nmi();
}

uint8_t TC0140SYT::slave_comm_r()
{
    uint8_t r = 0;
    switch (submode_) {
        case 0: r = slavedata_[submode_++]; break;
        case 1: status_ &= ~PORT01_FULL; r = slavedata_[submode_++]; break;
        case 2: r = slavedata_[submode_++]; break;
        case 3: status_ &= ~PORT23_FULL; r = slavedata_[submode_++]; break;
        case 4: r = status_; break;
        default: break;
    }
    update_nmi();
    return r;
}

} // namespace vp::taitoz
