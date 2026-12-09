"""Write out/assembly-viewer.html: the whole box in 3D in a web browser (drag to turn, scroll to zoom).

Printed parts in their assembled places, plus plain stand-ins for the battery, breadboard, ESP32,
screen, button and knob so you can see how everything fits. Needs internet for the 3D library.

Run:  cadpy assembly_view.py
"""

import base64
import json
from pathlib import Path

from build123d import Box, Cylinder, Pos, export_stl

import battery_tray as bt
import shell_and_top as st

TRAY_H = bt.H  # the shell sits on the tray
OUT = Path(__file__).parent / "out"


def up(part, dz=TRAY_H):
    return Pos(0, 0, dz) * part


def stand_ins():
    a = st.CC
    return {
        "battery": (bt.box(bt.PACK_X0, bt.BAY_Y0, bt.FLOOR, bt.PACK_W, bt.PACK_L, bt.PACK_T), "#9aa0a6", 0),
        "breadboard": (up(bt.box(st.BX0, st.BY0, st.Z_BB, st.BOARD_W, st.BOARD_L, st.BOARD_T)), "#3f8f4f", 1),
        "ESP32": (up(bt.box(st.ESP_X - st.ESP_W / 2, st.BY0, st.Z_BT, st.ESP_W, st.ESP_L, st.ESP_H)), "#222222", 1),
        "screen": (
            up(Pos(*st.SCREEN_C, st.Z_HU - 4.3) * Box(st.SCREEN_BOARD, st.SCREEN_BOARD, 4.3, align=a)),
            "#1e5fbf",
            2,
        ),
        "button": (up(Pos(*st.BUTTON, st.Z_BT) * Cylinder(st.BUTTON_CAP / 2, st.BUTTON_H, align=a)), "#c62828", 1),
        "knob": (up(Pos(*st.KNOB, st.Z_BT) * Cylinder(st.KNOB_W / 2, st.KNOB_H, align=a)), "#e0a800", 1),
    }


def parts():
    return {
        "battery tray": (bt.tray(), "#d9c7a7", 0),
        "middle shell": (up(st.shell()), "#e6dccb", 1),
        "top hood": (up(st.top_hood()), "#cbb994", 2),
        "top plate": (up(st.top_plate()), "#cbb994", 2),
    }


def stl_b64(part, name):
    p = OUT / f".view-{name.replace(' ', '-')}.stl"
    export_stl(part, str(p), tolerance=0.02, angular_tolerance=0.2)
    data = base64.b64encode(p.read_bytes()).decode()
    p.unlink()
    return data


HTML = """<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><title>CoffeeProbe box - 3D view</title>
<style>
 body { margin:0; font-family:-apple-system,system-ui,sans-serif; background:#f4f1ec; overflow:hidden; }
 #ui { position:absolute; top:12px; left:12px; background:#fffdf9ee; border:1px solid #ddd5c8; border-radius:10px;
       padding:12px 14px; font-size:14px; line-height:1.6; max-width:260px; }
 #ui h1 { font-size:16px; margin:0 0 6px; } .sw { display:inline-block; width:11px; height:11px; border-radius:2px;
       margin-right:4px; vertical-align:-1px; border:1px solid #0003; } small { color:#666; }
</style>
<script type="importmap">{"imports":{"three":"https://unpkg.com/three@0.160.0/build/three.module.js",
 "three/addons/":"https://unpkg.com/three@0.160.0/examples/jsm/"}}</script>
</head><body>
<div id="ui"><h1>CoffeeProbe box</h1>
<small>Drag to turn, scroll to zoom, right-drag to move. The USB end is at the back, the knob and button at the front.</small><br>
<label>Pull apart <input id="ex" type="range" min="0" max="40" value="0"></label>
<div id="list"></div>
<small>Printed parts are tan. Stand-ins (not printed) are coloured.</small></div>
<script type="module">
import * as THREE from 'three';
import { OrbitControls } from 'three/addons/controls/OrbitControls.js';
import { STLLoader } from 'three/addons/loaders/STLLoader.js';
const ITEMS = __ITEMS__;
const scene = new THREE.Scene(); scene.background = new THREE.Color('#f4f1ec');
const cam = new THREE.PerspectiveCamera(35, innerWidth/innerHeight, 1, 2000);
const r = new THREE.WebGLRenderer({antialias:true}); r.setSize(innerWidth, innerHeight); r.setPixelRatio(devicePixelRatio);
document.body.appendChild(r.domElement);
scene.add(new THREE.HemisphereLight('#ffffff', '#8a7f70', 1.6));
const d = new THREE.DirectionalLight('#ffffff', 1.4); d.position.set(80, -120, 160); scene.add(d);
const root = new THREE.Group(); root.rotation.x = -Math.PI/2; scene.add(root);  // model Z up -> screen up
const loader = new STLLoader(), meshes = [], list = document.getElementById('list');
for (const it of ITEMS) {
  const bin = Uint8Array.from(atob(it.stl), c => c.charCodeAt(0)).buffer;
  const g = loader.parse(bin); g.computeVertexNormals();
  const m = new THREE.Mesh(g, new THREE.MeshStandardMaterial({color: it.color, roughness: 0.7, metalness: 0.0}));
  m.userData.level = it.level; root.add(m); meshes.push(m);
  const lab = document.createElement('label');
  lab.innerHTML = `<input type="checkbox" checked> <span class="sw" style="background:${it.color}"></span>${it.name}`;
  lab.querySelector('input').onchange = e => { m.visible = e.target.checked; };
  list.appendChild(lab); list.appendChild(document.createElement('br'));
}
const box = new THREE.Box3().setFromObject(root), c = box.getCenter(new THREE.Vector3());
const ctl = new OrbitControls(cam, r.domElement); ctl.target.copy(c);
cam.position.set(c.x + 110, c.y + 120, c.z - 170); ctl.update();
document.getElementById('ex').oninput = e => { for (const m of meshes) m.position.z = m.userData.level * e.target.value; };
addEventListener('resize', () => { cam.aspect = innerWidth/innerHeight; cam.updateProjectionMatrix(); r.setSize(innerWidth, innerHeight); });
(function loop(){ requestAnimationFrame(loop); r.render(scene, cam); })();
</script></body></html>
"""

if __name__ == "__main__":
    items = []
    for name, (part, color, level) in {**parts(), **stand_ins()}.items():
        part = bt.as_built(part)  # same flip as the exported parts
        items.append({"name": name, "color": color, "level": level, "stl": stl_b64(part, name)})
    (OUT / "assembly-viewer.html").write_text(HTML.replace("__ITEMS__", json.dumps(items)))
    print(f"wrote {OUT / 'assembly-viewer.html'}")
