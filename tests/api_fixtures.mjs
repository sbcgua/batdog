// Selected API values shared by simulator contract and browser presentation tests.
// Keep these independent of production simulator data and presentation logic.
export const representativeBatteries = Object.freeze(
  [
    { name: 'Demo Full', soc_pct: 100, current_a: 0, activity: 'Idle' },
    { name: 'Demo Half', soc_pct: 50, current_a: 0, activity: 'Idle' },
    { name: 'Demo Load', soc_pct: 80, current_a: -4, activity: 'Discharging' },
    { name: 'Demo Charge', soc_pct: 30, current_a: 5, activity: 'Charging' },
  ].map((entry) => Object.freeze(entry))
);
