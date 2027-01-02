// Simple drawings, as in the install tool. What belongs to one camera (its back, its mode dial, the names of its buttons) comes from its
// folder in cameras/; here: the computer with the cable, and what a menu on the camera's display looks like.
"use strict";

// drawing makes a picture. want: press = the part to point at, title / rows / mark = a menu on the display with the row to choose
function drawing(svg, want = {}) {
  const box = document.createElement("div");
  box.innerHTML = svg; // ours, checked when the program is built
  const root = box.querySelector("svg");
  if (!root) return null;
  root.setAttribute("aria-hidden", "true");
  for (const part of root.querySelectorAll(".part")) part.classList.toggle("on", part.dataset.part === want.press);
  const display = root.querySelector(".display");
  if (display && want.rows) {
    const at = (k) => +display.getAttribute(k), x = at("x"), y = at("y"), w = at("width");
    const add = (tag, attrs, text = "") => {
      const e = document.createElementNS("http://www.w3.org/2000/svg", tag);
      for (const [k, v] of Object.entries(attrs)) e.setAttribute(k, v);
      e.textContent = text;
      root.append(e);
    };
    add("rect", { x, y, width: w, height: 26, rx: 8, fill: "#2a2d35" });
    add("text", { x: x + 14, y: y + 18, "font-size": 14, "font-weight": 700, fill: "#ece9e3" }, want.title);
    want.rows.forEach(([name, value], i) => {
      const on = i + 1 === want.mark, look = { y: y + 54 + 27 * i, "font-size": 14, "font-weight": on ? 700 : 400, fill: on ? "#ece9e3" : "#8d8a85" };
      add("text", { x: x + 18, ...look }, name);
      add("text", { x: x + w - 16, "text-anchor": "end", ...look }, value);
      if (on) add("rect", { x: x + 4, y: y + 36 + 27 * i, width: w - 8, height: 26, rx: 4, fill: "none", stroke: "#ff5a46", "stroke-width": 3 });
    });
  }
  return root;
}

// the camera on its cable
function connection(svg) {
  const root = drawing(`<svg viewBox="0 0 520 350">
    <rect x="40" y="70" width="230" height="150" rx="10" fill="#141519" stroke="#5d626c" stroke-width="3"/><rect x="54" y="84" width="202" height="122" rx="4" fill="#25272d"/>
    <path d="M20 236 H290 L276 254 H34Z" fill="#25272d" stroke="#5d626c" stroke-width="3"/>
    <path d="M288 246 C322 250 312 222 345 222" fill="none" stroke="#ff5a46" stroke-width="6" stroke-linecap="round"/></svg>`);
  const camera = drawing(svg, { press: "power" });
  if (camera) {
    for (const [k, v] of Object.entries({ x: 330, y: 150, width: 187, height: 126 })) camera.setAttribute(k, v);
    root.append(camera);
  }
  return root;
}
