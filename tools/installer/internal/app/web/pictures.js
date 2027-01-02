// Simple drawings. The camera is the back of the EOS R6, as in the part names of Canon's manual: power switch on
// the left shoulder, MENU at the top left, SET in the middle of the large dial, Playback and the trash can below it.
"use strict";

const PICTURES = (() => {
  const line = "#5d626c", body = "#25272d", dark = "#141519", ink = "#ece9e3", hot = "#ff5a46";
  const svg = (w, h, inner) => `<svg viewBox="0 0 ${w} ${h}" aria-hidden="true" font-family="system-ui, 'Segoe UI', sans-serif">${inner}</svg>`;

  // the back of the camera; on: what to point at; screen: what the display shows
  const back = (on, screen = "") => {
    const ring = { power: `<circle class="ring" cx="92" cy="60" r="34"/>`, play: `<circle class="ring" cx="404" cy="300" r="28"/>`,
      set: `<circle class="ring" cx="434" cy="226" r="27"/>`, trash: `<circle class="ring" cx="464" cy="300" r="28"/>`,
      menu: `<circle class="ring" cx="128" cy="100" r="25"/>` }[on] || "";
    const c = (k) => on === k ? hot : "#33363d", t = (k) => on === k ? "#1b0b08" : ink;
    return svg(520, 350, `
      <path d="M40 92 Q40 72 62 72 H190 L214 30 H322 L344 72 H462 Q486 72 488 96 V308 Q488 332 464 332 H62 Q40 332 40 308Z" fill="${body}" stroke="${line}" stroke-width="3"/>
      <rect x="222" y="40" width="92" height="44" rx="10" fill="${dark}" stroke="${line}" stroke-width="2"/>
      <rect x="66" y="48" width="52" height="24" rx="8" fill="${c("power")}" stroke="${line}" stroke-width="2"/>
      <text x="92" y="65" text-anchor="middle" font-size="13" font-weight="700" fill="${t("power")}">ON</text>
      <circle cx="128" cy="100" r="13" fill="${c("menu")}" stroke="${line}" stroke-width="2"/>
      <text x="160" y="105" font-size="13" font-weight="700" fill="${ink}">MENU</text>
      <rect x="62" y="122" width="290" height="192" rx="8" fill="${dark}" stroke="${line}" stroke-width="2"/>${screen}
      <circle cx="434" cy="226" r="50" fill="#1b1d21" stroke="${line}" stroke-width="3"/>
      <circle cx="434" cy="226" r="20" fill="${c("set")}" stroke="${line}" stroke-width="2"/>
      <text x="434" y="231" text-anchor="middle" font-size="13" font-weight="700" fill="${t("set")}">SET</text>
      <circle cx="434" cy="134" r="15" fill="#33363d" stroke="${line}" stroke-width="2"/>
      <circle cx="404" cy="300" r="15" fill="${c("play")}" stroke="${line}" stroke-width="2"/>
      <path d="M399 292 L413 300 L399 308Z" fill="${t("play")}"/>
      <circle cx="464" cy="300" r="15" fill="${c("trash")}" stroke="${line}" stroke-width="2"/>
      <path d="M457 295 H471 M462 295 V292 H466 V295 M459 295 L460 308 H468 L469 295" fill="none" stroke="${t("trash")}" stroke-width="2"/>${ring}`);
  };
  const row = (y, a, b, strong) => `<text x="80" y="${y}" font-size="14" fill="${strong ? ink : "#8d8a85"}" font-weight="${strong ? 700 : 400}">${a}</text>
      <text x="336" y="${y}" text-anchor="end" font-size="14" fill="${strong ? ink : "#8d8a85"}" font-weight="${strong ? 700 : 400}">${b}</text>`;
  const wrench = `<path transform="translate(190 128) scale(.9)" d="M17 3a6 6 0 0 0-8 7L2 17l3 3 7-7a6 6 0 0 0 7-8l-3 3-3-1-1-3z" fill="#e9b23c"/>`;
  const shape = (x, y, s, fill, text = "") => `<g transform="translate(${x} ${y}) scale(${s})"><path d="M0 6 Q0 0 6 0 H52 L70 18 V90 Q70 96 64 96 H6 Q0 96 0 90Z" fill="${fill}" stroke="${line}" stroke-width="2"/>
      <path d="M12 8 V24 M22 8 V24 M32 8 V24 M42 8 V24" stroke="#c9a65a" stroke-width="5"/><text x="35" y="66" text-anchor="middle" font-size="17" font-weight="700" fill="${ink}">${text}</text></g>`;

  return {
    card: svg(72, 98, shape(1, 1, 1, "#33363d")),
    camera: back(""),
    firmware: back("menu", `${wrench}<rect x="66" y="276" width="282" height="28" rx="4" fill="none" stroke="${hot}" stroke-width="3"/>${row(178, "Multi function lock", "")}${row(206, "Custom shooting mode", "")}${row(234, "Battery info.", "")}${row(262, "Copyright information", "")}${row(295, "Firmware", "Ver. 1.9.0", true)}`),
    format: back("menu", `${wrench}<rect x="66" y="230" width="282" height="28" rx="4" fill="none" stroke="${hot}" stroke-width="3"/>${row(178, "Record func+card/folder sel.", "")}${row(206, "File numbering", "")}${row(249, "Format card", "", true)}`),
    power: back("power"), powerOff: back("power").replace(">ON<", ">OFF<"), play: back("play"), set: back("set"),
    trash: back("trash", `<rect x="62" y="122" width="290" height="26" rx="8" fill="#2a2d35"/><text x="76" y="140" font-size="14" font-weight="700" fill="${ink}">Magic Lantern</text>${row(176, "Open gate", "OFF")}${row(202, "RAW video", "OFF")}${row(228, "Shutter", "Default")}${row(254, "Gyro data", "OFF")}`),
    wait: back("", `<circle cx="207" cy="218" r="40" fill="none" stroke="${line}" stroke-width="5"/><path d="M207 194 V218 L224 230" fill="none" stroke="${hot}" stroke-width="6" stroke-linecap="round"/>`),
    // the side with the card door open, seen from outside: the screen is on the left, the lens on the right
    slot2: svg(520, 350, `
      <path d="M70 92 Q70 70 92 70 H330 Q352 70 352 92 V308 Q352 330 330 330 H92 Q70 330 70 308Z" fill="${body}" stroke="${line}" stroke-width="3"/>
      <rect x="352" y="120" width="92" height="160" rx="10" fill="#1b1d21" stroke="${line}" stroke-width="3"/>
      <rect x="52" y="110" width="18" height="170" rx="5" fill="${dark}" stroke="${line}" stroke-width="2"/>
      <rect x="120" y="120" width="180" height="170" rx="12" fill="${dark}" stroke="${line}" stroke-width="2"/>
      <rect x="146" y="140" width="38" height="104" rx="5" fill="#000" stroke="${line}" stroke-width="2"/>
      <rect x="236" y="140" width="38" height="104" rx="5" fill="${hot}" stroke="${hot}" stroke-width="2"/>
      <text x="165" y="282" text-anchor="middle" font-size="24" font-weight="700" fill="#8d8a85">1</text>
      <text x="255" y="282" text-anchor="middle" font-size="24" font-weight="700" fill="${hot}">2</text>
      <rect class="ring" x="227" y="131" width="56" height="122" rx="9"/>
      <text x="34" y="306" text-anchor="middle" font-size="16" fill="#8d8a85">screen</text><text x="398" y="306" text-anchor="middle" font-size="16" fill="#8d8a85">lens</text>`),
    // a computer and a card on its way in
    computer: svg(520, 350, `<rect x="120" y="50" width="330" height="206" rx="14" fill="${body}" stroke="${line}" stroke-width="3"/>
      <rect x="138" y="68" width="294" height="170" rx="4" fill="${dark}"/><path d="M84 286 H486 L470 312 Q468 316 460 316 H110 Q102 316 100 312Z" fill="${body}" stroke="${line}" stroke-width="3"/>
      ${shape(22, 214, .72, hot)}<path d="M84 250 h34 m-11 -10 l11 10 l-11 10" fill="none" stroke="${hot}" stroke-width="5" stroke-linecap="round" stroke-linejoin="round"/>
      ${shape(258, 104, .95, "#33363d", "SD")}`),
    good: svg(520, 350, `${shape(180, 40, 2.6, "#33363d")}<circle cx="348" cy="254" r="54" fill="#1f3325" stroke="#7fc98a" stroke-width="5"/><path d="M322 255 l18 19 l34 -40" fill="none" stroke="#7fc98a" stroke-width="10" stroke-linecap="round" stroke-linejoin="round"/>`),
    bad: svg(520, 350, `${shape(180, 40, 2.6, "#33363d")}<circle cx="348" cy="254" r="54" fill="#37201d" stroke="${hot}" stroke-width="5"/><path d="M348 224 v34 M348 278 v2" fill="none" stroke="${hot}" stroke-width="11" stroke-linecap="round"/>`),
  };
})();
