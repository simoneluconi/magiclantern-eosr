// The picture alone, for OBS and others. It comes back by itself when the camera or the program does, and is black
// without one: no frozen picture.
"use strict";
const img = document.getElementById("camera");
const here = location.pathname.replace(/\/$/, "");
let n = 0, up = false;
img.hidden = true;
async function look() {
  let on = "";
  try {
    const r = await fetch(here + "/on", { cache: "no-store" });
    if (r.ok) on = await r.text();
  } catch { /* the program is not running */ }
  if (!on) up = false;
  else if (!up) { up = true; img.src = here + "/picture?" + ++n; }
  img.hidden = on !== "1";
  setTimeout(look, 1000);
}
img.onerror = () => { up = false; };
look();
