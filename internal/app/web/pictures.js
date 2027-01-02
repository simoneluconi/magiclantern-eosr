// Simple drawings, as in the install tool. The camera is the back of the EOS R6, as in the part names of Canon's manual: power switch on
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
  const bar = (title) => `<rect x="62" y="122" width="290" height="26" rx="8" fill="#2a2d35"/><text x="76" y="140" font-size="14" font-weight="700" fill="${ink}">${title}</text>`;
  // a movie camera, as on the dial
  const movie = (x, y, k, fill) => `<g transform="translate(${x} ${y}) scale(${k})" fill="${fill}"><rect x="-22" y="-10" width="30" height="22" rx="4"/><path d="M10 -2 L24 -11 V13 L10 4Z"/><circle cx="-14" cy="-17" r="7"/><circle cx="1" cy="-17" r="7"/></g>`;
  const word = (deg, t, on) => { const a = (deg - 90) * Math.PI / 180, x = 260 + 92 * Math.cos(a), y = 176 + 92 * Math.sin(a);
    return `<text x="${x}" y="${y + 7}" text-anchor="middle" font-size="20" font-weight="700" fill="${on ? hot : "#8d8a85"}">${t}</text>`; };

  return {
    connect: svg(520, 350, `
      <rect x="40" y="70" width="230" height="150" rx="10" fill="${dark}" stroke="${line}" stroke-width="3"/><rect x="54" y="84" width="202" height="122" rx="4" fill="#25272d"/>
      <path d="M20 236 H290 L276 254 H34Z" fill="${body}" stroke="${line}" stroke-width="3"/>
      <path d="M288 246 C322 250 312 222 345 222" fill="none" stroke="${hot}" stroke-width="6" stroke-linecap="round"/>
      <g transform="translate(330 150) scale(.36)">${back("").replace(/^<svg[^>]*>|<\/svg>$/g, "")}</g>
      <circle class="ring" cx="364" cy="172" r="17"/>`),
    camera: back(""), power: back("power"),
    trash: back("trash", `${bar("Movie")}${row(176, "Open gate 4K", "OFF")}${row(202, "4K DCI", "OFF")}${row(228, "RAW video (CRM)", "OFF")}${row(254, "Shutter", "Default")}`),
    modules: back("trash", `${bar("Modules")}${row(176, "gyrolog", "OFF")}${row(202, "pixshift", "OFF")}${row(228, "bleusb", "OFF")}${row(256, "usbcam", "ON", true)}<rect x="66" y="238" width="282" height="26" rx="4" fill="none" stroke="${hot}" stroke-width="3"/>`),
    usbcam: back("", `${bar("Modules")}${row(176, "gyrolog", "OFF")}${row(202, "pixshift", "OFF")}${row(228, "bleusb", "OFF")}${row(256, "usbcam", "ON", true)}<rect x="66" y="238" width="282" height="26" rx="4" fill="none" stroke="${hot}" stroke-width="3"/>`),
    menu: back("menu", `${bar("SHOOT")}${row(176, "Movie rec. quality", "4K")}${row(202, "Movie cropping", "Disable")}${row(228, "IS (Image Stabilizer) mode", "")}`),
    dial: svg(520, 350, `
      <circle cx="260" cy="176" r="128" fill="${body}" stroke="${line}" stroke-width="3"/><circle cx="260" cy="176" r="60" fill="#1b1d21" stroke="${line}" stroke-width="3"/>
      ${word(45, "B")}${word(80, "M")}${word(115, "Av")}${word(150, "Tv")}${word(185, "P")}${word(220, "Fv")}${word(255, "A+")}${word(300, "C1")}
      ${movie(262, 88, 1.15, hot)}<circle class="ring" cx="262" cy="84" r="36"/>
      <path d="M260 30 L250 12 H270Z" fill="${ink}"/>`),
  };
})();
