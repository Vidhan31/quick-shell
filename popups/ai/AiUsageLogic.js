.pragma library

function monthsToDays(m) {
  switch (m) {
    case 1: return 30;
    case 3: return 90;
    case 6: return 180;
    case 12: return 365;
    default: return m * 30;
  }
}

function daysToMonths(d) {
  switch (d) {
    case 30: return 1;
    case 90: return 3;
    case 180: return 6;
    case 365: return 12;
    default: return 1;
  }
}

function donutPeriods(selectedMonths) {
  return ["Today", "Week", selectedMonths === 1 ? "Month" : (selectedMonths + "m")];
}

function periodSubtitle(period, selectedMonths) {
  if (period === 0) return "today";
  if (period === 1) return "this week";
  return selectedMonths === 1 ? "past 30 days" : ("past " + (selectedMonths * 30) + " days");
}

function formatMoney(value) {
  return "$" + Number(value || 0).toFixed(2);
}

function compactWith(monitor, value) {
  if (monitor && typeof monitor.compact === "function") {
    return monitor.compact(value);
  }
  const v = Number(value) || 0;
  if (v >= 1e6) return (v / 1e6).toFixed(1) + "M";
  return v.toString();
}

function splitForPeriod(monitor, period) {
  if (!monitor) return null;
  if (period === 0) return monitor.todaySplit;
  if (period === 1) return monitor.weekSplit;
  return monitor.lastDaysSplit;
}

function tokensForPeriod(monitor, period) {
  if (!monitor) return 0;
  if (period === 0) return monitor.todayTokens;
  if (period === 1) return monitor.weekTokens;
  return monitor.lastDaysTokens;
}

function mapModelRows(monitor, src) {
  if (!monitor || !monitor.monthModels) return [];
  return monitor.monthModels.map(function (m) {
    return {
      name: m.name,
      tokens: monitor.compact(m.tokens),
      raw: m.tokens,
      input: m.input || 0,
      output: m.output || 0,
      cacheRead: m.cacheRead || 0,
      cacheWrite: m.cacheWrite || 0,
      reasoning: m.reasoning || 0,
      cost: m.cost || 0,
      src: src
    };
  });
}

function mapSourceRows(monitor) {
  if (!monitor || !monitor.monthSources) return [];
  return monitor.monthSources.map(function (s) {
    return {
      name: s.name,
      tokens: monitor.compact(s.tokens),
      raw: s.tokens
    };
  });
}

function buildSingleChartData(monitor, period, selectedMonths) {
  if (!monitor) {
    return { input: 0, output: 0, cacheRead: 0, cacheWrite: 0, reasoning: 0, totalText: "--", totalSub: "tokens" };
  }
  const s = splitForPeriod(monitor, period);
  const t = tokensForPeriod(monitor, period);
  return {
    input: s ? (s.input || 0) : 0,
    output: s ? (s.output || 0) : 0,
    cacheRead: s ? (s.cacheRead || 0) : 0,
    cacheWrite: s ? (s.cacheWrite || 0) : 0,
    reasoning: s ? (s.reasoning || 0) : 0,
    totalText: monitor.compact(t),
    totalSub: periodSubtitle(period, selectedMonths)
  };
}

function buildCombinedChartData(ocMonitor, agyMonitor, period, selectedMonths) {
  if (!ocMonitor || !agyMonitor) {
    return {
      input: 0, output: 0, cacheRead: 0, cacheWrite: 0, reasoning: 0,
      totalText: "--", totalSub: "tokens", ocTokens: 0, agyTokens: 0
    };
  }
  const ocS = splitForPeriod(ocMonitor, period);
  const agyS = splitForPeriod(agyMonitor, period);
  const ocT = tokensForPeriod(ocMonitor, period);
  const agyT = tokensForPeriod(agyMonitor, period);
  const total = ocT + agyT;
  return {
    input: (ocS ? (ocS.input || 0) : 0) + (agyS ? (agyS.input || 0) : 0),
    output: (ocS ? (ocS.output || 0) : 0) + (agyS ? (agyS.output || 0) : 0),
    cacheRead: (ocS ? (ocS.cacheRead || 0) : 0) + (agyS ? (agyS.cacheRead || 0) : 0),
    cacheWrite: ocS ? (ocS.cacheWrite || 0) : 0,
    reasoning: (ocS ? (ocS.reasoning || 0) : 0) + (agyS ? (agyS.reasoning || 0) : 0),
    totalText: ocMonitor.compact(total),
    totalSub: periodSubtitle(period, selectedMonths),
    ocTokens: ocT,
    agyTokens: agyT
  };
}

function mergeRecentConversations(monitors, pricing, limit) {
  const combined = [];
  for (let mIdx = 0; mIdx < monitors.length; ++mIdx) {
    const mon = monitors[mIdx];
    const list = (mon && mon.recentConversations) ? mon.recentConversations : [];
    for (let i = 0; i < list.length; ++i) {
      const item = list[i];
      let cost = item.cost || 0;
      if (cost <= 0 && pricing && item.model) {
        const hypo = pricing.costForModel(
          item.model,
          item.input || 0,
          item.output || 0,
          item.cacheRead || 0,
          item.cacheWrite || 0,
          item.reasoning || 0
        );
        if (hypo > 0) cost = hypo;
      }
      combined.push({
        id: item.id || "",
        title: item.title || "(untitled)",
        workspace: item.workspace || "",
        source: item.source || "oc",
        subSource: item.subSource || "",
        model: item.model || "",
        timestampMs: item.timestampMs || 0,
        tokens: item.tokens || 0,
        input: item.input || 0,
        output: item.output || 0,
        cacheRead: item.cacheRead || 0,
        cacheWrite: item.cacheWrite || 0,
        reasoning: item.reasoning || 0,
        cost: cost
      });
    }
  }
  combined.sort(function (a, b) {
    return (b.timestampMs || 0) - (a.timestampMs || 0);
  });
  return combined.slice(0, limit);
}

function buildCostRows(allModels, pricing) {
  if (!pricing) return [];
  const rows = [];
  for (let i = 0; i < allModels.length; ++i) {
    const m = allModels[i];
    const inp = m.input || 0;
    const out = m.output || 0;
    const cr = m.cacheRead || 0;
    const cw = m.cacheWrite || 0;
    const rz = m.reasoning || 0;
    const hypo = pricing.costForModel(m.name, inp, out, cr, cw, rz);
    const isPriced = !isNaN(hypo);
    const meta = pricing.priceForModel(m.name);
    const savings = (isPriced && typeof pricing.savingsForModel === "function")
      ? pricing.savingsForModel(m.name, cr)
      : 0;
    rows.push({
      name: m.name,
      src: m.src,
      tokensText: m.tokens,
      rawTokens: m.raw,
      hypo: isPriced ? hypo : NaN,
      isPriced: isPriced,
      savings: savings,
      provider: meta.provider || "",
      family: meta.family || "",
      viaFallback: meta.viaFallback === true,
      isOverride: meta.isOverride === true,
      costSource: meta.costSource || (isPriced ? "official" : "unpriced"),
      matchedId: meta.matchedId || m.name,
      input: inp,
      output: out,
      cacheRead: cr,
      cacheWrite: cw,
      reasoning: rz,
      rateIn: meta.input || 0,
      rateOut: meta.output || 0,
      rateCacheRead: meta.cacheRead || 0,
      rateCacheWrite: meta.cacheWrite || 0
    });
  }
  rows.sort(function (a, b) {
    if (a.isPriced && b.isPriced) return b.hypo - a.hypo;
    if (a.isPriced && !b.isPriced) return -1;
    if (!a.isPriced && b.isPriced) return 1;
    return b.rawTokens - a.rawTokens;
  });
  return rows;
}

function sumHypo(costRows, src) {
  let s = 0;
  for (let i = 0; i < costRows.length; ++i) {
    const h = costRows[i].hypo;
    if (costRows[i].src === src && !isNaN(h)) s += h;
  }
  return s;
}

function sumSavings(costRows, src) {
  let s = 0;
  for (let i = 0; i < costRows.length; ++i) {
    const r = costRows[i];
    if ((src === "all" || r.src === src) && r.savings && !isNaN(r.savings)) s += r.savings;
  }
  return s;
}

function formatPricingStatus(pricing) {
  if (!pricing) return "pricing unavailable";
  if (pricing.busy) return "updating official rates…";
  if (pricing.ready && pricing.lastRefresh !== "") return "official rates · updated " + pricing.lastRefresh;
  if (pricing.error !== "") return pricing.error;
  return "loading official rates…";
}
