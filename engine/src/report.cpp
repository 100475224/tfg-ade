#include "report.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

namespace tfg {

namespace {

int year_of(const MarketData& data, int day) { return data.date[static_cast<std::size_t>(day)] / 10000; }

const char* method_name(VarMethod m) { return m == VarMethod::Historical ? "historical" : "parametric"; }

constexpr VarMethod kMethods[] = {VarMethod::Historical, VarMethod::Parametric};

void check_net(const Frame& frame, const std::vector<double>& net, const char* who) {
  if (frame.data == nullptr) throw std::invalid_argument(std::string(who) + ": el marco no tiene datos");
  if (net.size() != frame.n_days()) {
    throw std::invalid_argument(std::string(who) + ": la serie tiene " + std::to_string(net.size()) +
                                " días y el marco " + std::to_string(frame.n_days()));
  }
}

std::string span_label(const MarketData& data, int first, int last) {
  return iso_date(data.date[static_cast<std::size_t>(first)]) + "/" + iso_date(data.date[static_cast<std::size_t>(last)]);
}

// Posición en la curva -> día de cierre. La posición 0 es el cierre anterior al primer rendimiento.
// En un rango que empieza con el periodo ese cierre no existe (la cartera nace el primer día), así
// que se toma el primer día del periodo.
int curve_position_to_day(const Frame& frame, int range_first_day, int position) {
  return std::max(range_first_day + position - 1, frame.first_day);
}

Metrics full_metrics(const Frame& frame, const std::vector<double>& net) {
  return compute_metrics(net, frame.bench, 0, net.size());
}

std::string status_name(BreakevenStatus s) {
  switch (s) {
    case BreakevenStatus::Crosses: return "crosses";
    case BreakevenStatus::AlwaysAbove: return "always_above";
    case BreakevenStatus::AlwaysBelow: return "always_below";
    case BreakevenStatus::Undefined: return "undefined";
  }
  return "undefined";
}

}  // namespace

// ------------------------------------------------------------------------ regímenes

std::vector<Segment> regime_segments(const MarketData& data, int first_day, int last_day, double threshold) {
  if (first_day < 0 || last_day < first_day || last_day >= static_cast<int>(data.n_days())) {
    throw std::invalid_argument("regime_segments: el periodo [" + std::to_string(first_day) + ", " +
                                std::to_string(last_day) + "] no está dentro de los datos");
  }
  const std::vector<Episode> episodes = bear_episodes(data.spy_price, threshold);
  std::vector<Segment> segments;
  int cursor = first_day;
  for (const Episode& e : episodes) {
    const int peak = static_cast<int>(e.peak);
    const int trough = static_cast<int>(e.trough);
    const int lo = std::max(peak + 1, first_day);   // el rendimiento del día del máximo no es del tramo
    const int hi = std::min(trough, last_day);
    if (lo > hi) continue;
    if (lo > cursor) {
      Segment bull;
      bull.regime = Regime::Bull;
      bull.first_day = cursor;
      bull.last_day = lo - 1;
      segments.push_back(bull);
    }
    Segment bear;
    bear.regime = Regime::Bear;
    bear.first_day = lo;
    bear.last_day = hi;
    bear.peak_day = peak;
    bear.trough_day = trough;
    bear.clipped = peak + 1 < first_day || trough > last_day;
    segments.push_back(bear);
    cursor = hi + 1;
  }
  if (cursor <= last_day) {
    Segment bull;
    bull.regime = Regime::Bull;
    bull.first_day = cursor;
    bull.last_day = last_day;
    segments.push_back(bull);
  }
  return segments;
}

Frame make_frame(const MarketData& data, const SimResult& period) {
  Frame frame;
  frame.data = &data;
  frame.first_day = period.first_day;
  frame.last_day = period.last_day;
  frame.bench = benchmarks_for(data, period);
  frame.segments = regime_segments(data, period.first_day, period.last_day);
  return frame;
}

// ----------------------------------------------------------------------------- métricas

MetricRow range_row(const Frame& frame, const std::string& scenario, const std::string& arm, double cost_bp,
                    const std::string& scope, const std::string& label, const std::vector<double>& net,
                    std::size_t begin, std::size_t end) {
  check_net(frame, net, "range_row");
  if (begin >= end || end > net.size()) throw std::invalid_argument("range_row: rango vacío o fuera de la serie");
  MetricRow row;
  row.scenario = scenario;
  row.arm = arm;
  row.cost_bp = cost_bp;
  row.scope = scope;
  row.label = label;
  row.first_day = frame.first_day + static_cast<int>(begin);
  row.last_day = frame.first_day + static_cast<int>(end) - 1;
  row.n = end - begin;
  if (row.n >= 3) {
    row.metrics = compute_metrics(net, frame.bench, begin, end);
    const Drawdown& d = row.metrics->drawdown;
    if (d.depth < 0.0) {
      row.dd_peak_day = curve_position_to_day(frame, row.first_day, d.peak);
      row.dd_trough_day = curve_position_to_day(frame, row.first_day, d.trough);
      if (d.recovery >= 0) row.dd_recovery_day = curve_position_to_day(frame, row.first_day, d.recovery);
    }
  }
  return row;
}

MetricRow full_row(const Frame& frame, const std::string& scenario, const std::string& arm, double cost_bp,
                   const std::vector<double>& net) {
  return range_row(frame, scenario, arm, cost_bp, "full", "all", net, 0, net.size());
}

std::vector<MetricRow> year_rows(const Frame& frame, const std::string& scenario, const std::string& arm,
                                 double cost_bp, const std::vector<double>& net) {
  check_net(frame, net, "year_rows");
  std::vector<MetricRow> rows;
  std::size_t begin = 0;
  while (begin < net.size()) {
    const int year = year_of(*frame.data, frame.first_day + static_cast<int>(begin));
    std::size_t end = begin + 1;
    while (end < net.size() && year_of(*frame.data, frame.first_day + static_cast<int>(end)) == year) ++end;
    rows.push_back(range_row(frame, scenario, arm, cost_bp, "year", std::to_string(year), net, begin, end));
    begin = end;
  }
  return rows;
}

std::vector<MetricRow> regime_rows(const Frame& frame, const std::string& scenario, const std::string& arm,
                                   double cost_bp, const std::vector<double>& net) {
  check_net(frame, net, "regime_rows");
  std::vector<MetricRow> rows;
  const MarketData& data = *frame.data;
  struct Gathered {
    std::vector<double> net, spy, rf;
  };
  Gathered bull, bear;
  for (const Segment& s : frame.segments) {
    const std::size_t begin = static_cast<std::size_t>(s.first_day - frame.first_day);
    const std::size_t end = static_cast<std::size_t>(s.last_day - frame.first_day) + 1;
    const bool is_bear = s.regime == Regime::Bear;
    const std::string label = is_bear ? span_label(data, s.peak_day, s.trough_day) : span_label(data, s.first_day, s.last_day);
    MetricRow row = range_row(frame, scenario, arm, cost_bp, is_bear ? "bear" : "bull", label, net, begin, end);
    row.clipped = s.clipped;
    rows.push_back(std::move(row));
    Gathered& g = is_bear ? bear : bull;
    for (std::size_t i = begin; i < end; ++i) {
      g.net.push_back(net[i]);
      g.spy.push_back(frame.bench.spy[i]);
      g.rf.push_back(frame.bench.risk_free[i]);
    }
  }
  const auto aggregate = [&](const Gathered& g, const char* scope) {
    if (g.net.empty()) return;
    MetricRow row;
    row.scenario = scenario;
    row.arm = arm;
    row.cost_bp = cost_bp;
    row.scope = scope;
    row.label = "all";
    row.n = g.net.size();
    if (row.n >= 3) row.metrics = compute_metrics(g.net, g.spy, g.rf, 0, g.net.size());
    rows.push_back(std::move(row));
  };
  aggregate(bull, "bull_all");
  aggregate(bear, "bear_all");
  return rows;
}

std::vector<MetricRow> metric_rows(const Frame& frame, const std::string& scenario, const std::string& arm,
                                   double cost_bp, const std::vector<double>& net) {
  std::vector<MetricRow> rows;
  rows.push_back(full_row(frame, scenario, arm, cost_bp, net));
  for (MetricRow& r : year_rows(frame, scenario, arm, cost_bp, net)) rows.push_back(std::move(r));
  for (MetricRow& r : regime_rows(frame, scenario, arm, cost_bp, net)) rows.push_back(std::move(r));
  return rows;
}

// -------------------------------------------------------------------------------- VaR

std::vector<VarRow> var_rows(const Frame& frame, const std::string& scenario, const std::string& arm,
                             double cost_bp, const std::vector<double>& net) {
  check_net(frame, net, "var_rows");
  std::vector<VarRow> rows;
  for (const VarMethod method : kMethods) {
    for (const double c : kVarLevels) {
      VarRow r;
      r.scenario = scenario;
      r.arm = arm;
      r.cost_bp = cost_bp;
      r.method = method;
      r.confidence = c;
      r.var = value_at_risk(method, net, 0, net.size(), c);
      rows.push_back(r);
    }
  }
  return rows;
}

ExceptionReport exception_report(const Frame& frame, const std::string& scenario, const std::string& arm,
                                 const std::vector<GridRun>& runs, const WalkForwardResult& wf) {
  check_net(frame, wf.net, "exception_report");
  if (wf.steps.empty()) throw std::invalid_argument("exception_report: el walk-forward no tiene pasos");
  const MarketData& data = *frame.data;
  const double cost = wf.options.cost_bp;

  struct Pool {
    std::size_t n = 0, exceptions = 0;
  };
  Pool pool[2][kVarLevels.size()];

  ExceptionReport report;
  for (const Step& step : wf.steps) {
    if (step.grid_index >= runs.size()) throw std::invalid_argument("exception_report: índice de rejilla fuera de rango");
    const GridRun& run = runs[step.grid_index];
    const std::vector<double> in_sample = net_returns(run.sim, cost);
    const std::size_t fit_begin = static_cast<std::size_t>(step.window_first_day - run.sim.first_day);
    const std::size_t fit_end = static_cast<std::size_t>(step.window_last_day - run.sim.first_day) + 1;

    // Días de ese año dentro de la curva encadenada.
    std::size_t test_begin = wf.net.size(), test_end = 0;
    for (std::size_t k = 0; k < wf.net.size(); ++k) {
      if (year_of(data, frame.first_day + static_cast<int>(k)) != step.year) continue;
      test_begin = std::min(test_begin, k);
      test_end = k + 1;
    }
    if (test_begin >= test_end) throw std::logic_error("exception_report: el año " + std::to_string(step.year) + " no tiene días");

    for (std::size_t m = 0; m < 2; ++m) {
      for (std::size_t c = 0; c < kVarLevels.size(); ++c) {
        ExceptionRow row;
        row.scenario = scenario;
        row.arm = arm;
        row.cost_bp = cost;
        row.year = step.year;
        row.method = kMethods[m];
        row.confidence = kVarLevels[c];
        row.var = value_at_risk(row.method, in_sample, fit_begin, fit_end, row.confidence);
        const std::size_t exceptions = count_exceptions(wf.net, test_begin, test_end, row.var);
        row.test = exception_test(test_end - test_begin, exceptions, row.confidence);
        pool[m][c].n += row.test.n;
        pool[m][c].exceptions += exceptions;
        report.by_year.push_back(row);
      }
    }
  }
  for (std::size_t m = 0; m < 2; ++m) {
    for (std::size_t c = 0; c < kVarLevels.size(); ++c) {
      PooledExceptionRow row;
      row.scenario = scenario;
      row.arm = arm;
      row.cost_bp = cost;
      row.method = kMethods[m];
      row.confidence = kVarLevels[c];
      row.test = exception_test(pool[m][c].n, pool[m][c].exceptions, row.confidence);
      report.pooled.push_back(row);
    }
  }
  return report;
}

// ----------------------------------------------------------------- parámetros elegidos

std::vector<ChoiceRow> choice_rows(const std::string& scenario, const std::string& arm, const WalkForwardResult& wf) {
  std::vector<ChoiceRow> rows;
  for (const Step& step : wf.steps) rows.push_back(ChoiceRow{scenario, arm, wf.options.cost_bp, step});
  return rows;
}

// ----------------------------------------------------------------------- umbral de coste

Breakeven breakeven_cost(const std::vector<double>& costs, const std::vector<double>& diff) {
  if (costs.size() != diff.size() || costs.size() < 2) {
    throw std::invalid_argument("breakeven_cost: hacen falta al menos dos niveles y una diferencia por nivel");
  }
  for (std::size_t i = 0; i < costs.size(); ++i) {
    if (!std::isfinite(costs[i])) throw std::invalid_argument("breakeven_cost: un coste no es finito");
    if (i > 0 && !(costs[i] > costs[i - 1])) throw std::invalid_argument("breakeven_cost: los costes deben ser estrictamente crecientes");
  }
  Breakeven result;
  for (const double d : diff) {
    if (std::isnan(d)) return result;   // Undefined, coste 0
  }
  if (diff.front() <= 0.0) {
    result.status = BreakevenStatus::AlwaysBelow;
    result.cost_bp = costs.front();
    return result;
  }
  for (std::size_t i = 1; i < diff.size(); ++i) {
    if (diff[i] <= 0.0) {
      result.status = BreakevenStatus::Crosses;
      result.cost_bp = costs[i - 1] + diff[i - 1] / (diff[i - 1] - diff[i]) * (costs[i] - costs[i - 1]);
      return result;
    }
  }
  result.status = BreakevenStatus::AlwaysAbove;
  result.cost_bp = costs.back();
  return result;
}

// ------------------------------------------------------------------------------ informe

void add_strategy(Report& report, const MarketData& data, const Schedule& schedule, const std::string& scenario,
                  const std::string& arm, const std::vector<GridRun>& runs,
                  const std::vector<WalkForwardResult>& by_cost) {
  if (by_cost.empty()) throw std::invalid_argument("add_strategy: no hay walk-forwards");
  const WalkForwardOptions& first = by_cost.front().options;
  for (std::size_t i = 0; i < by_cost.size(); ++i) {
    const WalkForwardOptions& o = by_cost[i].options;
    if (i > 0 && !(o.cost_bp > by_cost[i - 1].options.cost_bp)) {
      throw std::invalid_argument("add_strategy: los costes deben ir en orden estrictamente creciente");
    }
    if (o.first_oos_year != first.first_oos_year || o.last_oos_year != first.last_oos_year ||
        o.window_years != first.window_years) {
      throw std::invalid_argument("add_strategy: todos los costes deben compartir periodo y ventana");
    }
  }
  const Frame frame = make_frame(data, by_cost.front().sim);
  std::vector<double> costs;
  std::vector<double> cagr, sharpe;
  for (const WalkForwardResult& wf : by_cost) {
    const double cost = wf.options.cost_bp;
    costs.push_back(cost);
    for (MetricRow& r : metric_rows(frame, scenario, arm, cost, wf.net)) report.metrics.push_back(std::move(r));
    for (VarRow& r : var_rows(frame, scenario, arm, cost, wf.net)) report.var.push_back(std::move(r));
    report.curves.push_back(CurveRow{scenario, arm, cost, frame.first_day, wf.net});
    ExceptionReport ex = exception_report(frame, scenario, arm, runs, wf);
    for (ExceptionRow& r : ex.by_year) report.exceptions.push_back(std::move(r));
    for (PooledExceptionRow& r : ex.pooled) report.pooled_exceptions.push_back(std::move(r));
    for (ChoiceRow& r : choice_rows(scenario, arm, wf)) report.choices.push_back(std::move(r));
    const Metrics m = full_metrics(frame, wf.net);
    cagr.push_back(m.cagr);
    sharpe.push_back(m.sharpe);
  }
  if (by_cost.size() < 2) return;

  // Referencias: SPY sin coste y el control a cada coste, sobre el mismo periodo.
  const SimResult control = simulate_control(data, schedule, first.first_oos_year, first.last_oos_year);
  const Metrics spy = full_metrics(frame, frame.bench.spy);
  const auto push = [&](const char* versus, const char* measure, const std::vector<double>& diff) {
    report.breakevens.push_back(BreakevenRow{scenario, arm, versus, measure, breakeven_cost(costs, diff)});
  };
  std::vector<double> d_cagr_spy, d_sharpe_spy, d_cagr_ctl, d_sharpe_ctl;
  for (std::size_t i = 0; i < costs.size(); ++i) {
    const Metrics ctl = full_metrics(frame, net_returns(control, costs[i]));
    d_cagr_spy.push_back(cagr[i] - spy.cagr);
    d_sharpe_spy.push_back(sharpe[i] - spy.sharpe);
    d_cagr_ctl.push_back(cagr[i] - ctl.cagr);
    d_sharpe_ctl.push_back(sharpe[i] - ctl.sharpe);
  }
  push("SPY", "cagr", d_cagr_spy);
  push("SPY", "sharpe", d_sharpe_spy);
  push("Control", "cagr", d_cagr_ctl);
  push("Control", "sharpe", d_sharpe_ctl);
}

void add_references(Report& report, const MarketData& data, const Schedule& schedule, const std::string& scenario,
                    int first_oos_year, int last_oos_year, const std::vector<double>& costs) {
  const SimResult control = simulate_control(data, schedule, first_oos_year, last_oos_year);
  const Frame frame = make_frame(data, control);
  for (const double cost : costs) {
    const std::vector<double> net = net_returns(control, cost);
    for (MetricRow& r : metric_rows(frame, scenario, "Control", cost, net)) report.metrics.push_back(std::move(r));
    for (VarRow& r : var_rows(frame, scenario, "Control", cost, net)) report.var.push_back(std::move(r));
    report.curves.push_back(CurveRow{scenario, "Control", cost, frame.first_day, net});
  }
  for (MetricRow& r : metric_rows(frame, scenario, "SPY", 0.0, frame.bench.spy)) report.metrics.push_back(std::move(r));
  for (VarRow& r : var_rows(frame, scenario, "SPY", 0.0, frame.bench.spy)) report.var.push_back(std::move(r));
  report.curves.push_back(CurveRow{scenario, "SPY", 0.0, frame.first_day, frame.bench.spy});
}

void add_grid_sweep(Report& report, const MarketData& data, const Schedule& schedule, const std::string& scenario,
                    const std::vector<GridRun>& runs, int first_oos_year, int last_oos_year,
                    const std::vector<double>& costs) {
  const int last_day = schedule.year_end_day(last_oos_year);
  if (last_day < 0) throw std::invalid_argument("add_grid_sweep: el año " + std::to_string(last_oos_year) + " no está en los datos");
  const std::size_t first_decision = first_decision_of_year(schedule, first_oos_year);
  for (const GridRun& run : runs) {
    const SimResult sim = simulate(data, schedule, run.plan, first_decision, last_day);
    const Frame frame = make_frame(data, sim);
    for (const double cost : costs) {
      report.metrics.push_back(full_row(frame, scenario, label(run.params), cost, net_returns(sim, cost)));
    }
  }
}

// ------------------------------------------------------------------------------- CSV

std::string iso_date(int yyyymmdd) {
  if (yyyymmdd <= 0) return "";
  char buf[16];
  std::snprintf(buf, sizeof buf, "%04d-%02d-%02d", yyyymmdd / 10000, yyyymmdd / 100 % 100, yyyymmdd % 100);
  return buf;
}

std::string csv_field(const std::string& text) {
  if (text.find_first_of(",\"\n\r") == std::string::npos) return text;
  std::string out = "\"";
  for (const char c : text) {
    if (c == '"') out += '"';
    out += c;
  }
  out += '"';
  return out;
}

std::string csv_number(double value) {
  if (std::isnan(value)) return "";
  if (std::isinf(value)) return value > 0 ? "inf" : "-inf";
  char buf[40];
  std::snprintf(buf, sizeof buf, "%.17g", value);
  return buf;
}

namespace {

std::string day_date(const MarketData& data, int day) {
  if (day < 0) return "";
  return iso_date(data.date[static_cast<std::size_t>(day)]);
}

class Csv {
 public:
  explicit Csv(const char* header) { out_ = header; out_ += '\n'; }
  Csv& field(const std::string& s) { sep(); out_ += csv_field(s); return *this; }
  Csv& number(double v) { sep(); out_ += csv_number(v); return *this; }
  Csv& integer(long long v) { sep(); out_ += std::to_string(v); return *this; }
  Csv& flag(bool b) { sep(); out_ += b ? '1' : '0'; return *this; }
  void end() { out_ += '\n'; first_ = true; }
  std::string str() const { return out_; }

 private:
  void sep() { if (!first_) out_ += ','; first_ = false; }
  std::string out_;
  bool first_ = true;
};

}  // namespace

std::string metrics_csv(const MarketData& data, const std::vector<MetricRow>& rows) {
  Csv csv("scenario,arm,cost_bp,scope,label,clipped,first_date,last_date,n,cagr,volatility,sharpe,alpha,alpha_t,"
          "beta,beta_t,r2,nw_lags,tracking_error,information_ratio,max_drawdown,dd_peak_date,dd_trough_date,"
          "dd_recovery_date");
  for (const MetricRow& r : rows) {
    csv.field(r.scenario).field(r.arm).number(r.cost_bp).field(r.scope).field(r.label).flag(r.clipped)
        .field(day_date(data, r.first_day)).field(day_date(data, r.last_day)).integer(static_cast<long long>(r.n));
    if (r.metrics) {
      const Metrics& m = *r.metrics;
      csv.number(m.cagr).number(m.volatility).number(m.sharpe).number(m.capm.alpha).number(m.capm.alpha_t)
          .number(m.capm.beta).number(m.capm.beta_t).number(m.capm.r2).integer(m.capm.lags)
          .number(m.tracking_error).number(m.information_ratio).number(m.drawdown.depth);
    } else {
      for (int i = 0; i < 12; ++i) csv.field("");
    }
    csv.field(day_date(data, r.dd_peak_day)).field(day_date(data, r.dd_trough_day)).field(day_date(data, r.dd_recovery_day));
    csv.end();
  }
  return csv.str();
}

std::string var_csv(const std::vector<VarRow>& rows) {
  Csv csv("scenario,arm,cost_bp,method,confidence,var");
  for (const VarRow& r : rows) {
    csv.field(r.scenario).field(r.arm).number(r.cost_bp).field(method_name(r.method)).number(r.confidence).number(r.var);
    csv.end();
  }
  return csv.str();
}

std::string exceptions_csv(const std::vector<ExceptionRow>& rows) {
  Csv csv("scenario,arm,cost_bp,year,method,confidence,var,n,exceptions,expected,z,understates_risk");
  for (const ExceptionRow& r : rows) {
    csv.field(r.scenario).field(r.arm).number(r.cost_bp).integer(r.year).field(method_name(r.method))
        .number(r.confidence).number(r.var).integer(static_cast<long long>(r.test.n))
        .integer(static_cast<long long>(r.test.exceptions)).number(r.test.expected).number(r.test.z)
        .flag(r.test.understates_risk);
    csv.end();
  }
  return csv.str();
}

std::string pooled_exceptions_csv(const std::vector<PooledExceptionRow>& rows) {
  Csv csv("scenario,arm,cost_bp,method,confidence,n,exceptions,expected,z,understates_risk");
  for (const PooledExceptionRow& r : rows) {
    csv.field(r.scenario).field(r.arm).number(r.cost_bp).field(method_name(r.method)).number(r.confidence)
        .integer(static_cast<long long>(r.test.n)).integer(static_cast<long long>(r.test.exceptions))
        .number(r.test.expected).number(r.test.z).flag(r.test.understates_risk);
    csv.end();
  }
  return csv.str();
}

std::string choices_csv(const MarketData& data, const std::vector<ChoiceRow>& rows) {
  Csv csv("scenario,arm,cost_bp,year,family,fast,slow,lookback,hold,skip_month,label,grid_index,window_first_date,"
          "window_last_date,in_sample_sharpe,in_sample_mean,in_sample_turnover,by_mean");
  for (const ChoiceRow& r : rows) {
    const Step& s = r.step;
    csv.field(r.scenario).field(r.arm).number(r.cost_bp).integer(s.year)
        .field(s.params.family == Family::Crossover ? "crossover" : "momentum").integer(s.params.fast)
        .integer(s.params.slow).integer(s.params.lookback).integer(s.params.hold).flag(s.params.skip_month)
        .field(label(s.params)).integer(static_cast<long long>(s.grid_index))
        .field(day_date(data, s.window_first_day)).field(day_date(data, s.window_last_day))
        .number(s.in_sample_sharpe).number(s.in_sample_mean).number(s.in_sample_turnover).flag(s.by_mean);
    csv.end();
  }
  return csv.str();
}

std::string breakevens_csv(const std::vector<BreakevenRow>& rows) {
  Csv csv("scenario,arm,versus,measure,status,cost_bp");
  for (const BreakevenRow& r : rows) {
    csv.field(r.scenario).field(r.arm).field(r.versus).field(r.measure).field(status_name(r.breakeven.status));
    if (r.breakeven.status == BreakevenStatus::Undefined) csv.field(""); else csv.number(r.breakeven.cost_bp);
    csv.end();
  }
  return csv.str();
}

std::string curves_csv(const MarketData& data, const std::vector<CurveRow>& rows) {
  Csv csv("scenario,arm,cost_bp,date,net_return");
  for (const CurveRow& r : rows) {
    for (std::size_t k = 0; k < r.net.size(); ++k) {
      csv.field(r.scenario).field(r.arm).number(r.cost_bp)
          .field(day_date(data, r.first_day + static_cast<int>(k))).number(r.net[k]);
      csv.end();
    }
  }
  return csv.str();
}

}  // namespace tfg
