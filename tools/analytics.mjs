// Simulator counterpart of main/battery_analytics.hpp; all state is disposable.
export class BatteryAnalytics {
  constructor() {
    this.slots = Array(144).fill(null);
    this.bucket = null;
    this.minimum = null;
    this.minimumAt = 0;
    this.lastGood = null;
    this.elapsed = 0;
    this.session = false;
    this.paused = false;
    this.interrupted = false;
    this.failures = 0;
    this.currents = [];
    this.direction = 0;
  }
  pause() {
    this.paused = true;
    this.interrupted ||= this.session;
    this.currents = [];
    this.direction = 0;
  }
  expire(now, gap) {
    if (this.lastGood !== null && now - this.lastGood > gap) this.pause();
  }
  failed() {
    this.failures = Math.min(3, this.failures + 1);
    if (this.failures === 3) this.pause();
  }
  record(sample, now, gap) {
    this.expire(now, gap);
    const bucket = Math.floor(now / 600000);
    if (this.bucket === null || bucket - this.bucket >= 144) this.slots.fill(null);
    else for (let b = this.bucket + 1; b <= bucket; b++) this.slots[b % 144] = null;
    this.slots[bucket % 144] = sample.soc_pct;
    this.bucket = bucket;
    if (this.minimum === null || sample.soc_pct < this.minimum) {
      this.minimum = sample.soc_pct;
      this.minimumAt = now;
    }
    if (this.session && !this.paused) this.elapsed += now - this.lastGood;
    const direction = sample.current_a > 0.05 ? 1 : sample.current_a < -0.05 ? -1 : 0;
    if (direction > 0) {
      this.session = false;
      this.elapsed = 0;
      this.interrupted = false;
    } else if (direction < 0 && !this.session) {
      this.session = true;
      this.elapsed = 0;
      this.interrupted = false;
    }
    if (!direction || direction !== this.direction) this.currents = [];
    this.direction = direction;
    if (direction) {
      this.currents.push(Math.abs(sample.current_a));
      this.currents = this.currents.slice(-3);
    }
    this.lastGood = now;
    this.paused = false;
    this.failures = 0;
  }
  snapshot(sample, now, stale, gap, nominal = 100) {
    this.expire(now, gap);
    const average = this.currents.reduce((a, b) => a + b, 0) / this.currents.length;
    let estimate = null;
    if (
      !stale &&
      this.direction &&
      average > 0.05 &&
      Number.isFinite(sample.remaining_ah) &&
      sample.remaining_ah >= 0
    ) {
      if ((this.direction < 0 && sample.soc_pct === 0) || (this.direction > 0 && sample.soc_pct === 100))
        estimate = 0;
      else if (this.direction < 0) estimate = sample.remaining_ah / average;
      else if (sample.remaining_ah <= nominal) estimate = (nominal - sample.remaining_ah) / average;
    }
    const end = Math.floor(now / 600000);
    const soc_hex = Array.from({ length: 144 }, (_, i) => {
      const b = end - 143 + i;
      const soc =
        this.bucket === null || b < 0 || b > this.bucket || this.bucket - b >= 144
          ? null
          : this.slots[b % 144];
      return (soc ?? 255).toString(16).padStart(2, '0');
    }).join('');
    return {
      minimum_soc_pct: this.minimum,
      minimum_age_ms: this.minimum === null ? null : now - this.minimumAt,
      minimum_unix_ms: null,
      discharge_session: this.session,
      discharge_hours: this.session ? (this.elapsed + (this.paused ? 0 : now - this.lastGood)) / 3600000 : 0,
      discharge_paused: this.session && this.paused,
      discharge_interrupted: this.interrupted,
      missed_checks: this.failures,
      nominal_capacity_ah: nominal,
      capacity_source: 'nominal_unverified_bms',
      estimate_observations: this.currents.length,
      estimate_target: this.direction > 0 ? 'full' : this.direction < 0 ? 'empty' : 'none',
      estimate_hours: estimate,
      history: { slot_ms: 600000, end_age_ms: now % 600000, soc_hex },
    };
  }
}
