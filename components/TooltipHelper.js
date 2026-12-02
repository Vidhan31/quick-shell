.pragma library

function findHost(item) {
  if (item && item.barWindow && typeof item.barWindow.showTip === "function") return item.barWindow;
  let p = item ? item.parent : null;
  while (p) {
    if (typeof p.showTip === "function") return p;
    if (p.barWindow && typeof p.barWindow.showTip === "function") return p.barWindow;
    p = p.parent;
  }
  return null;
}

function show(item, anchorItem, text, subtext) {
  const host = findHost(item);
  if (host && typeof host.showTip === "function") {
    host.showTip(anchorItem || item, text, subtext || "");
  }
}

function hide(item) {
  const host = findHost(item);
  if (host && typeof host.hideTip === "function") {
    host.hideTip();
  }
}
