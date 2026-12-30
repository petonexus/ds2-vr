"""Player picture drafts and the OpenXR reading. No browser or game required."""
import json
import re
import shutil
import subprocess
import unittest
from pathlib import Path

PLAYER = Path(__file__).resolve().parents[1] / "player"
NODE = shutil.which("node")


@unittest.skipUnless(NODE, "Player script needs Node")
class Picture(unittest.TestCase):
    def page(self, steps):
        page = (PLAYER / "player.html").read_text(encoding="utf-8")
        script = (PLAYER / "player.js").read_text(encoding="utf-8")
        fields = re.findall(r'data-graphic="(\w+)"', page)
        self.assertEqual(fields, ["textures", "clouds", "terrain", "shadows", "lod", "reflections", "occlusion", "translucency"])
        rates = re.findall(r'data-hz="(\d+)" data-factor="(\d+)"', page)
        # Only the controls in this fixture, using the real event handlers and save payload.
        source = """
          const assert=require('node:assert/strict'), elements={}, t=(en,br)=>pt?br:en;
          let pt=false, busy=false, dirty=false, needsCheck=false, cancelledHere=false;
          let state={revision:'test',frames:1,picture:1,quality:2,own_scale:100,other_scale:65,
            preferred_hz:90,triple:false,quad80:false,ultra:false,hz:0};
          class Option {
            constructor(text,value) { this.textContent=text; this.value=value; }
            cloneNode() { return new Option(this.textContent,this.value); }
          }
          const $=id=>elements[id]??={value:'',checked:false,dataset:{},options:[],children:[],
            add(o){this.options.push(o);}, replaceChildren(...nodes){this.options=nodes;},
            get selectedOptions(){return this.options.filter(o=>o.value===this.value);}};
          const levels=$('graphics-level');
          ['Low','Medium','High'].forEach((name,i)=>levels.add(new Option(name,String(i))));
          levels.add({disabled:true,textContent:'Custom',value:'custom'});
          const fields=FIELDS.map($);
          const rows=RATES.map(([hz,factor])=>({dataset:{hz,factor},children:[{},{}],classList:{toggle(){}}}));
          const document={documentElement:{lang:'en'},querySelectorAll:selector=>
            selector.startsWith('#graphics-fields')?fields:selector.startsWith('#rate-help')?rows:[]};
          const closePreview=()=>{}, say=()=>{}, actions=()=>{}, image=()=>ratePreview($('frames').value==='0');
          const select=(id,value)=>$(id).dataset.value=String(value);
          const clearReportConsent=()=>{}, measurement=()=>{};
          let poll, reply;
          const setInterval=fn=>poll=fn, api=async action=>{assert.equal(action,'busy');return reply;};
        """.replace("FIELDS", json.dumps(fields)).replace("RATES", json.dumps(rates))
        for start, end in [
            ("function edit()", "function select("),
            ("const scaleKey =", "function image()"),
            ("function blocked(", "function calibrationReason("),
            ("function changes()", "const operations ="),
            ("$('triple').onchange=", "$('rate-advanced').ontoggle="),
        ]:
            source += script[script.index(start):script.index(end)] + "\n"
        source += script[script.index("let issuedPoll="):]
        source += """
          const change=(id,value)=>{ $(id).value=String(value); $(id).onchange(); };
          const ultra=on=>{ $('ultra').checked=on; $('ultra').onchange(); };
          state.graphics=[0,1,2,1,1,0,0,1];
          pictureSettings(state);
          image();
        """
        result = subprocess.run([NODE], input=source + "\n(async()=>{\n" + steps + "\n})();",
                                capture_output=True, encoding="utf-8", timeout=10)
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_controller_compatibility_survives_picture_changes(self):
        self.page("""
          const toggle=$('vr-controller-compatibility');
          toggle.checked=true;
          const before=changes();
          assert.equal(before.vr_controller_compatibility,true);
          toggle.checked=false;
          toggle.onchange();
          assert.ok(dirty);
          assert.deepEqual(changes(),{...before,vr_controller_compatibility:false});
          ultra(true);
          $('ultra-reset').onclick();
          assert.equal(changes().vr_controller_compatibility,false);
          toggle.checked=true;
          toggle.onchange();
          assert.equal(changes().vr_controller_compatibility,true);
        """)

    def test_ultra_restores_only_on_request_and_graphics_do_not_reset_vr(self):
        self.page("""
          const before=changes();
          ultra(true);
          assert.deepEqual(changes(),{...before,ultra:true,frames:0,quality:0,picture:0,own_scale:80,
            preferred_hz:72,triple:true,quad80:true});
          assert.equal(levels.value,'custom');
          ultra(false);
          assert.deepEqual(changes(),before);
          ultra(true);
          change('preferred-hz',90);
          const vr=vrChoices();
          change('graphics-level',2);
          assert.deepEqual(changes().graphics,Array(8).fill(2));
          change('textures',0);
          assert.equal(levels.value,'custom');
          assert.deepEqual(vrChoices(),vr);
          const custom=changes().graphics;
          ultra(false);
          ultra(true);
          assert.deepEqual(changes().graphics,custom);
          $('ultra-reset').onclick();
          assert.equal(levels.value,'0');
          assert.deepEqual(changes().graphics,Array(8).fill(0));
          assert.equal(changes().preferred_hz,72);
          assert.equal(changes().other_scale,65);
        """)

    def test_intermediate_drafts_the_full_picture_and_recognizes_saved_values(self):
        self.page(r"""
          $('vr-controller-compatibility').checked=true;
          const before=changes(), initial=vrChoices(), selected=()=>$('picture-presets').dataset.value;
          assert.match($('intermediate-settings').textContent,/Balanced · Detail · 100% · 90 Hz/);
          const expected={...before,ultra:true,frames:0,picture:0,quality:2,own_scale:100,
            preferred_hz:90,graphics:[2,1,2,0,2,1,0,1]};
          $('intermediate').onclick();
          assert.ok(dirty && !$('graphics-advanced').hidden);
          assert.deepEqual(changes(),expected);
          assert.equal(selected(),'1');
          assert.match($('rate-summary').textContent,/90 Hz · 30 pairs\/s × 3/);
          assert.equal(state.ultra,false);
          ultra(false);
          assert.deepEqual(vrChoices(),initial);
          ultra(true);
          $('intermediate').onclick();
          assert.deepEqual(changes(),{...expected,triple:true,quad80:true});
          // A matching fit from an older launcher has no stored preset identifier.
          state={...state,...expected,quad80:true};
          dirty=false;
          pictureSettings(state);
          assert.equal(selected(),'1');
          assert.ok(!dirty);
          change('reflections',2);
          assert.equal(selected(),'-1');
          change('reflections',1);
          assert.equal(selected(),'1');
          change('preferred-hz',120);
          assert.equal(selected(),'-1');
          $('intermediate').onclick();
          assert.equal(selected(),'1');
          $('ultra-reset').onclick();
          assert.equal(selected(),'0');
          assert.deepEqual(changes().graphics,Array(8).fill(0));
          assert.equal(changes().own_scale,80);
          assert.equal(changes().other_scale,65);
        """)

    def test_intermediate_respects_fixed_radeon_scale_and_hidden_preferences(self):
        self.page("""
          state.amd=true;
          state.own_scale=70;
          pt=true;
          pictureSettings(state);
          $('intermediate').onclick();
          assert.equal(changes().picture,1);
          assert.equal(changes().own_scale,70);
          assert.equal(changes().quality,2);
          assert.equal($('picture-presets').dataset.value,'1');
          assert.match($('intermediate-settings').textContent,/AMD FSR · Detalhe · 80% · 90 Hz/);
          assert.doesNotMatch($('intermediate-settings').textContent,/Balanced|100%/);
        """)

    def test_economy_at_80_is_independent_of_72(self):
        self.page("""
          ultra(true);
          const summary=()=>$('rate-summary').textContent;
          assert.match(summary(),/24 pairs\\/s × 3/);
          change('preferred-hz',80);
          assert.match(summary(),/20 pairs\\/s × 4/);
          change('multiplier',3);
          assert.equal(changes().quad80,false);
          assert.equal(changes().triple,true);
          assert.match(summary(),/26.7 pairs\\/s × 3/);
          change('preferred-hz',90);
          assert.ok($('economy-row').hidden && $('economy80-row').hidden);
          assert.ok($('multiplier').disabled);
          change('preferred-hz',72);
          assert.match(summary(),/24 pairs\\/s × 3/);
        """)

    def test_live_poll_replaces_old_hz_without_resetting_a_draft(self):
        self.page("""
          pt=true;
          ultra(true);
          const draft=changes();
          Object.assign(state,{running:true,game_detected:true,hz:72});
          reply={running:true,game_detected:true,hz:90};
          await poll();
          assert.equal($('last').textContent,'OpenXR agora · 90 Hz');
          assert.equal($('rate-summary').textContent,$('last').textContent);
          assert.match($('rate-hint').textContent,/Meta salva · 30 pares\\/s × 3/);
          assert.doesNotMatch($('rate-hint').textContent,/72 Hz|80 Hz/);
          assert.ok($('economy-row').hidden && $('economy80-row').hidden);
          reply.hz=0;
          await poll();
          assert.doesNotMatch($('rate-summary').textContent,/Hz/);
          assert.equal($('home-rate').textContent,'');
          assert.deepEqual(changes(),draft);
        """)
