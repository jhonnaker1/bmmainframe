//
// profiles.js
//
// This file is part of BMMainframe. See LICENSE for licensing details.
//
// The Profiles page: more than one mainframe on the card (src/port/profiles.c).
// Changing profile starts the machine again; the Pi goes on running.
//

import { $ } from "./util.js";
import * as api from "./api.js";
import { loadMachine } from "./machine.js";

let busy = false;
let request = 0;

function status(text, error = false) {
  $("pf-status").className = error ? "msg err" : "msg";
  $("pf-status").textContent = text;
}

function button(text, run, className = "btn") {
  const b = document.createElement("button");
  b.type = "button";
  b.className = className;
  b.textContent = text;
  b.addEventListener("click", run);
  return b;
}

function card(p, running) {
  const el = document.createElement("div");
  el.className = "pf-card" + (running ? " running" : "");
  const name = document.createElement("h3");
  name.textContent = p.name;
  el.append(name);
  if (running) {
    const note = document.createElement("span");
    note.className = "pf-running";
    note.textContent = "Running now";
    el.append(note);
  }
  const rows = document.createElement("dl");
  for (const [k, v] of [["System", p.machine], ...p.media.map((m) => [m.drive, m.image])]) {
    const dt = document.createElement("dt");
    dt.textContent = k;
    const dd = document.createElement("dd");
    dd.textContent = v;
    rows.append(dt, dd);
  }
  el.append(rows);
  const actions = document.createElement("div");
  actions.className = "pf-actions";
  if (!running) actions.append(button("Switch to", () => switchTo(p), "btn btn-primary"));
  if (p.id !== "main") actions.append(button("Rename…", () => rename(p)));
  if (p.id !== "main" && !running) actions.append(button("Delete…", () => remove(p)));
  if (actions.childElementCount) el.append(actions);
  return el;
}

export async function loadProfiles() {
  const mine = ++request;
  let list;
  try {
    list = await api.getProfiles();
  } catch (e) {
    if (mine === request) status("Could not read the profiles — " + e.message, true);
    return;
  }
  if (mine !== request) return;
  $("pf-list").replaceChildren(...list.profiles.map((p) => card(p, p.id === list.running)));
  if (list.message && !$("pf-status").textContent) status(list.message, true);
}

// One change at a time, then the list again.
async function change(doing, done, call) {
  if (busy) return;
  busy = true;
  status(doing);
  try {
    await call();
    status(done);
  } catch (e) {
    status(e.message, true);
  }
  busy = false;
  await loadProfiles();
}

function switchTo(p) {
  if (!confirm("Switch to “" + p.name + "”?\n\nThe mainframe is switched off, and on with the other system. Shut this one down first.")) return;
  change("Switching to " + p.name + "…", "Now running as " + p.name + ".", async () => {
    await api.switchProfile(p.id);
    await loadMachine();  // its name in the other pages
  });
}

function create() {
  const name = (prompt("Name of the new profile (it starts with the settings as they are now):") || "").trim();
  if (!name) return;
  change("Making " + name + "…", "Now running as " + name + ".", () => api.createProfile(name));
}

function rename(p) {
  const name = (prompt("Rename “" + p.name + "” to:", p.name) || "").trim();
  if (!name || name === p.name) return;
  change("Renaming " + p.name + "…", "Renamed " + p.name + " to " + name + ".",
         () => api.renameProfile(p.id, name));
}

function remove(p) {
  if (!confirm("Delete the profile “" + p.name + "”?\n\nIts settings are lost; the system's files are kept.")) return;
  change("Deleting " + p.name + "…", "Deleted " + p.name + ".", () => api.deleteProfile(p.id));
}

export function initProfiles() {
  $("pf-new").addEventListener("click", create);
  $("pf-refresh").addEventListener("click", () => { status(""); loadProfiles(); });
}
