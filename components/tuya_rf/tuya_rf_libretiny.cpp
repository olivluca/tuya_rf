#include "tuya_rf.h"
#include "esphome/core/log.h"
#include "esphome/core/application.h"
#include "radio.h"
#include "tuya_rf_polarity.h"
#include "tuya_rf_timing.h"
#include <cinttypes>
#include <new>
#ifdef USE_LIBRETINY

namespace esphome {
namespace tuya_rf {

static const char *const TAG = "tuya_rf";

void IRAM_ATTR HOT RemoteReceiverComponentStore::gpio_intr(RemoteReceiverComponentStore *arg) {
  const uint32_t now = micros();
  // If the lhs is 1 (rising edge) we should write to an uneven index and vice versa
  const uint32_t next = (arg->buffer_write_at + 1) % arg->buffer_size;
  const bool level = !arg->pin.digital_read();
  if (!polarity::isr_accepts(level, next))
    return;

  // If next is buffer_read, we have hit an overflow
  if (next == arg->buffer_read_at)
    return;

  const uint32_t last_change = arg->buffer[arg->buffer_write_at];
  const uint32_t time_since_change = now - last_change;
  if (time_since_change <= arg->filter_us)
    return;

  arg->buffer[arg->buffer_write_at = next] = now;
}

void TuyaRfComponent::turn_on_receiver() {
  if (this->receiver_disabled_) {
    this->receiver_disabled_ = false;
    this->set_receiver(true);
  } else {
    ESP_LOGD(TAG, "receiver already active");
  }
}

void TuyaRfComponent::turn_off_receiver() {
  if (!this->receiver_disabled_) {
    this->receiver_disabled_ = true;
    this->set_receiver(false);
  } else {
    ESP_LOGD(TAG, "receiver already disabled");
  }
}

bool TuyaRfComponent::set_frequency(uint32_t frequency) {
  if (RF_SetFrequency(frequency) != 0) {
    ESP_LOGE(TAG, "Unsupported frequency %" PRIu32 " Hz", frequency);
    return false;
  }
  this->frequency_ = frequency;
  ESP_LOGD(TAG, "frequency set to %.3f MHz", frequency / 1e6f);
  // the new registers are loaded by StartTx/StartRx, restart the receiver if it is running
  if (!this->receiver_disabled_ && !this->transmitting_) {
    this->start_rx_();
  }
  return true;
}

void TuyaRfComponent::set_receiver(bool on) {
  if (on) {
    ESP_LOGD(TAG, "starting receiver");
    auto &s = this->store_;
    if (s.buffer == NULL) {
      ESP_LOGD(TAG, "first time starting the receiver, allocating buffer");
      s.buffer = new (std::nothrow) uint32_t[s.buffer_size];
      if (s.buffer == nullptr) {
        ESP_LOGE(TAG, "Cannot allocate the receive buffer (%" PRIu32 " entries); the receiver stays off",
                 s.buffer_size);
        this->receiver_disabled_ = true;
        return;
      }
      void *buf = (void *) s.buffer;
      memset(buf, 0, s.buffer_size * sizeof(uint32_t));
    }
    // First index is a space (signal is inverted)
    if (!this->RemoteReceiverBase::pin_->digital_read()) {
      s.buffer_write_at = s.buffer_read_at = 1;
    } else {
      s.buffer_write_at = s.buffer_read_at = 0;
    }
    this->RemoteReceiverBase::pin_->attach_interrupt(RemoteReceiverComponentStore::gpio_intr, &this->store_,
                                                     gpio::INTERRUPT_ANY_EDGE);
    this->high_freq_.start();
    if (!this->transmitting_) {
      this->start_rx_();
    }
  } else {
    ESP_LOGD(TAG, "stopping receiver");
    if (!this->transmitting_) {
      this->radio_result_(CMT2300A_GoStby(), "standby");
    }
    this->RemoteReceiverBase::pin_->detach_interrupt();
    this->high_freq_.stop();
  }
}

void TuyaRfComponent::setup() {
  this->RemoteTransmitterBase::pin_->setup();
  this->RemoteTransmitterBase::pin_->digital_write(false);
  this->RemoteReceiverBase::pin_->setup();
  if (RF_SetFrequency(this->frequency_) != 0) {
    ESP_LOGE(TAG, "Unsupported frequency %" PRIu32 " Hz", this->frequency_);
    this->mark_failed();
    return;
  }
  // Fail loudly: a missing radio or wrong SPI pins used to show only as
  // nothing being sent or received.
  if (!RF_Detect()) {
    ESP_LOGE(TAG, "CMT2300A not found over SPI: check sclk_pin, mosi_pin, csb_pin and fcsb_pin");
    this->mark_failed();
    return;
  }

  auto &s = this->store_;
  s.filter_us = this->filter_us_;
  s.pin = this->RemoteReceiverBase::pin_->to_isr();
  s.buffer_size = this->buffer_size_;

  if (s.buffer_size % 2 != 0) {
    // Make sure divisible by two. This way, we know that every 0bxxx0 index is a space and every 0bxxx1 index is a mark
    s.buffer_size++;
  }
  // the buffer will be allocated the first time the receiver is enabled

  this->set_receiver(!this->receiver_disabled_);
}

void TuyaRfComponent::dump_config() {
  ESP_LOGCONFIG(TAG, "Tuya Rf:");
  LOG_PIN("  Sclk Pin: ", this->sclk_pin_);
  LOG_PIN("  Mosi Pin: ", this->mosi_pin_);
  LOG_PIN("  Csb Pin: ", this->csb_pin_);
  LOG_PIN("  Fcsb Pin: ", this->fcsb_pin_);
  LOG_PIN("  Tx Pin: ", this->RemoteTransmitterBase::pin_);
  LOG_PIN("  Rx Pin: ", this->RemoteReceiverBase::pin_);
  ESP_LOGCONFIG(TAG, "  Frequency: %.3f MHz", this->frequency_ / 1e6f);
  // The driver handles the module's signal polarity itself (tuya_rf_polarity.h):
  // `inverted:` on either data pin flips it a second time.
  if (this->RemoteReceiverBase::pin_->is_inverted() || this->RemoteTransmitterBase::pin_->is_inverted()) {
    ESP_LOGW(TAG, "  'inverted' is set on rx_pin or tx_pin: remove it, codes would be received/sent inverted");
  }
  ESP_LOGCONFIG(TAG, "  Buffer Size: %" PRIu32, this->buffer_size_);
  ESP_LOGCONFIG(TAG, "  Tolerance: %" PRIu32 "%s", this->tolerance_,
                (this->tolerance_mode_ == remote_base::TOLERANCE_MODE_TIME) ? " us" : "%");
  ESP_LOGCONFIG(TAG, "  Filter out pulses shorter than: %" PRIu32 " us", this->filter_us_);
  ESP_LOGCONFIG(TAG, "  Signal start with a pulse between %" PRIu32 " and %" PRIu32 " us", this->start_pulse_min_us_,
                this->start_pulse_max_us_);
  ESP_LOGCONFIG(TAG, "  Signal is done after a pulse of %" PRIu32 " us", this->end_pulse_us_);
  if (this->receiver_disabled_) {
    ESP_LOGCONFIG(TAG, "  Receiver disabled");
  } else {
    ESP_LOGCONFIG(TAG, "  Receiver enabled");
  }
}

void TuyaRfComponent::await_target_time_() {
  const uint32_t current_time = micros();
  if (this->target_time_ == 0) {
    this->target_time_ = current_time;
  } else {
    while (!timing::time_reached(micros(), this->target_time_)) {
      // busy loop: interrupts may be off here, so no delayMicroseconds()
    }
  }
}

void TuyaRfComponent::mark_(uint32_t usec) {
  this->await_target_time_();
  this->RemoteTransmitterBase::pin_->digital_write(true);
  this->target_time_ += usec;
}

void TuyaRfComponent::space_(uint32_t usec) {
  this->await_target_time_();
  this->RemoteTransmitterBase::pin_->digital_write(false);
  this->target_time_ += usec;
}

// A radio step's result goes to the log and the component's warning status, so a
// radio that stops answering shows in Home Assistant instead of failing silently.
bool TuyaRfComponent::radio_result_(bool ok, const char *what) {
  if (ok) {
    this->status_clear_warning();
  } else {
    ESP_LOGE(TAG, "Radio: %s failed", what);
    this->status_set_warning();
  }
  return ok;
}

void TuyaRfComponent::start_rx_() {
  const int res = StartRx();
  if (res == 1) {
    ESP_LOGE(TAG, "Error Rf_Init");
  } else if (res == 2) {
    ESP_LOGE(TAG, "Error go rx");
  }
  this->radio_result_(res == 0, "rx start");
}

void TuyaRfComponent::wait_us_(uint32_t usec) {
  // With interrupts enabled: WiFi and the RTOS keep running.
  const uint32_t end = micros() + usec;
  while (!timing::time_reached(micros(), end)) {
    App.feed_wdt();
  }
}

void IRAM_ATTR TuyaRfComponent::send_internal(uint32_t send_times, uint32_t send_wait) {
  ESP_LOGD(TAG, "Sending remote code...");

  // Radio setup runs with interrupts enabled: RF_Init() waits with delay() and
  // millis() based timeouts, which need the RTOS tick.
  this->transmitting_ = true;
  this->RemoteTransmitterBase::pin_->digital_write(false);
  const int res = StartTx();
  if (res != 0) {
    if (res == 1) {
      ESP_LOGE(TAG, "Error Rf_Init");
    } else if (res == 2) {
      ESP_LOGE(TAG, "Error go tx");
    } else {
      ESP_LOGE(TAG, "Unknown error %d", res);
    }
    this->transmitting_ = false;
    this->radio_result_(false, "tx start");
    return;
  }
  this->radio_result_(true, "tx start");
  this->RemoteTransmitterBase::pin_->digital_write(false);

  // Lead-in with the carrier off; the timing of this gap is not critical.
  this->wait_us_(4700 - 2200);
  for (uint32_t i = 0; i < send_times; i++) {
    {
      // Interrupts off for one frame only, where the edges need exact timing,
      // never across repeats or gaps. Re-anchored every frame: on LibreTiny's
      // Beken targets micros() can jump when interrupts come back on.
      InterruptLock lock;
      this->target_time_ = 0;
      for (int32_t item : this->RemoteTransmitterBase::temp_.get_data()) {
        if (polarity::tx_carrier_on(item)) {
          this->mark_(item);
        } else {
          this->space_(-item);
        }
        App.feed_wdt();
      }
      this->space_(0);  // the last item ends: carrier off
    }
    if (i + 1 < send_times && send_wait > 0)
      this->wait_us_(send_wait);
  }
  this->wait_us_(2000);

  this->transmitting_ = false;
  if (this->receiver_disabled_) {
    this->radio_result_(CMT2300A_GoStby(), "standby");
  } else {
    // The receive interrupt ran between frames: drop whatever it recorded
    // while the radio was transmitting, then go back to rx mode.
    auto &s = this->store_;
    s.buffer_read_at = s.buffer_write_at;
    this->old_write_at_ = s.buffer_read_at;
    this->receive_started_ = false;
    this->start_rx_();
  }
}

/*
The rf input is quite noisy, so some heavy filtering must be done:

  - the signal is inverted (the pin gives 0 for mark, 1 for
    space, with the inversion the space is 0 and pulse is 1).

  - the starting pulse must be more than a specified duration
    (start_pulse_min_us_) but less than start_pulse_max_us_
    The default values work with my remote, I don't know if
    they are valid for other remotes.

  - the cmt2300a gives a very long pulse (90ms) at the end of a
    reception, the parameter to detect it is end_pulse_us_.
*/
void TuyaRfComponent::loop() {
  if (this->receiver_disabled_) {
    return;
  }
  auto &s = this->store_;

  // copy write at to local variables, as it's volatile
  const uint32_t write_at = s.buffer_write_at;
  const uint32_t dist = (s.buffer_size + write_at - s.buffer_read_at) % s.buffer_size;

  // signals must at least one rising and one leading edge
  if (dist <= 1)
    return;

  bool receive_end = false;

  // stop the reception if the end pulse never arrives
  if (receive_started_ && dist >= s.buffer_size - 5) {
    ESP_LOGVV(TAG, "Buffer overflow, restarting reception");
    receive_started_ = false;
#if 0
    uint32_t prev = s.buffer_read_at;
    s.buffer_read_at = (s.buffer_read_at + 1) % s.buffer_size;
    int32_t multiplier = s.buffer_read_at % 2 == 0 ? 1 : -1;
    for (uint32_t i = 0; prev != write_at; i++) {
      int32_t delta = s.buffer[s.buffer_read_at] - s.buffer[prev];

      ESP_LOGVV(TAG, "  i=%u buffer[%u]=%u - buffer[%u]=%u -> %d", i, s.buffer_read_at, s.buffer[s.buffer_read_at], prev,
                s.buffer[prev], delta * multiplier);
      prev = s.buffer_read_at;
      s.buffer_read_at = (s.buffer_read_at + 1) % s.buffer_size;
      multiplier *= -1;
    }
#endif
    s.buffer_read_at = s.buffer_write_at;
    old_write_at_ = s.buffer_read_at;
    return;
  }

  // now we check all the available data in the buffer from the old position read
  uint32_t new_write_at = old_write_at_;
  while (new_write_at != write_at) {
    uint32_t prev;
    if (new_write_at == 0) {
      prev = s.buffer_size - 1;
    } else {
      prev = new_write_at - 1;
    }
    uint32_t diff = s.buffer[new_write_at] - s.buffer[prev];
    // reception starts and ends with a pulse (transition to low, new value is 0)
    if (new_write_at % 2 == 0) {
      // check if it's a start or end pulse
      if (diff >= this->start_pulse_min_us_) {
        if (diff >= this->end_pulse_us_) {
          // it's a probable end pulse
          if (receive_started_) {
            receive_end = true;
            new_write_at = prev;
            break;
          } else {
            ESP_LOGVV(TAG, "Not receiving, ignoring ending pulse (%" PRIu32 ")", diff);
          }
        } else if (diff < this->start_pulse_max_us_) {
          // it's a new start pulse, discard old data and start again
          ESP_LOGVV(TAG, "Long pulse (%" PRIu32 "), start reception", diff);
          s.buffer_read_at = prev;
          receive_started_ = true;
        } else {
          ESP_LOGVV(TAG, "Starting pulse (%" PRIu32 ") too long, ignored", diff);
        }
      }
    } else if (receive_started_ && diff >= this->start_pulse_min_us_) {
      // pauses can never be longer than the start pulse
      ESP_LOGVV(TAG, "Long pause (%" PRIu32 ") during reception, restarting", diff);
      receive_started_ = false;
    }
    if (!receive_started_) {
      s.buffer_read_at = prev;
    }
    new_write_at = (new_write_at + 1) % s.buffer_size;
  }
  old_write_at_ = new_write_at;

  if (!receive_end) {
    return;
  }

  // here we have a supposedly valid sequence
  const uint32_t now = micros();

  receive_started_ = false;

  ESP_LOGVV(TAG, "read_at=%" PRIu32 " write_at=%" PRIu32 " dist=%" PRIu32 " now=%" PRIu32 " end=%" PRIu32 "",
            s.buffer_read_at, new_write_at, dist, now, static_cast<uint32_t>(s.buffer[new_write_at]));

  const uint32_t reserve_size = 1 + (s.buffer_size + new_write_at - s.buffer_read_at) % s.buffer_size;
  this->RemoteReceiverBase::temp_.clear();
  this->RemoteReceiverBase::temp_.reserve(reserve_size);
  // Signs per remote_base (tuya_rf_polarity.h): the gaps are negative, the marks positive.
  uint32_t read_at = s.buffer_read_at;
  const int32_t end_sign = polarity::ring_to_timings(
      s.buffer, s.buffer_size, read_at, new_write_at, [&](int32_t timing, uint32_t from, uint32_t to) {
        ESP_LOGVV(TAG, "  buffer[%" PRIu32 "]=%" PRIu32 " - buffer[%" PRIu32 "]=%" PRIu32 " -> %" PRId32, to,
                  static_cast<uint32_t>(s.buffer[to]), from, static_cast<uint32_t>(s.buffer[from]), timing);
        this->RemoteReceiverBase::temp_.push_back(timing);
      });
  s.buffer_read_at = read_at;
  this->RemoteReceiverBase::temp_.push_back(this->end_pulse_us_ * end_sign);

  this->call_listeners_dumpers_();
}

}  // namespace tuya_rf
}  // namespace esphome

#endif
