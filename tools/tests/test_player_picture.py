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
          const edit=()=>dirty=true, image=()=>ratePreview($('frames').value==='0');
          const select=(id,value)=>$(id).dataset.value=String(value);
          const clearReportConsent=()=>{}, measurement=()=>{};
          let poll, reply, notice;
          const say=message=>notice=message;
          const setInterval=fn=>poll=fn, api=async action=>{assert.equal(action,'busy');return reply;};
        """.replace("FIELDS", json.dumps(fields)).replace("RATES", json.dumps(rates))
        for start, end in [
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
          setVrChoices(state);
          graphicsValues([0,1,2,1,1,0,0,1]);
          image();
        """
        result = subprocess.run([NODE], input=source + "\n(async()=>{\n" + steps + "\n})();",
                                capture_output=True, encoding="utf-8", timeout=10)
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_menu_button_keeps_saved_guide_until_save_and_survives_picture_changes(self):
        self.page("""
          const menu=$('menu-button');
          ['Left Menu','L3','R3'].forEach((name,index)=>menu.add(new Option(name,String(index))));
          setControllerChoices({...state,menu_button:2});
          assert.equal(changes().menu_button,2);
          assert.match($('guide-menu-button').textContent,/R3/);
          change('menu-button',1);
          assert.ok(dirty);
          ultra(true);
          $('ultra-reset').onclick();
          assert.equal(changes().menu_button,1);
          assert.match($('guide-menu-button').textContent,/R3/);
          setControllerChoices({...state,menu_button:1});
          assert.match($('guide-menu-button').textContent,/L3/);
          setControllerChoices(state);
          assert.equal(changes().menu_button,0);
          assert.match($('guide-menu-button').textContent,/Left Menu/);
        """)

    def test_controller_compatibility_survives_picture_changes(self):
        self.page("""
          const toggle=$('vr-controller-compatibility'), before=changes();
          assert.equal(before.vr_controller_compatibility,false);
          toggle.checked=true;
          toggle.onchange();
          assert.ok(dirty);
          assert.deepEqual(changes(),{...before,vr_controller_compatibility:true});
          ultra(true);
          $('ultra-reset').onclick();
          assert.equal(changes().vr_controller_compatibility,true);
          toggle.checked=false;
          toggle.onchange();
          assert.equal(changes().vr_controller_compatibility,false);
        """)

    def test_custom_controls_keep_each_profile_and_restore_on_discard(self):
        self.page("""
          const standard=Array.from({length:13},(_,i)=>i);
          setControllerChoices({...state,menu_button:1});
          assert.deepEqual(changes().control_map,[1,0,...standard.slice(2)]);
          change('bind-0',4);
          assert.equal(changes().menu_button,0);
          assert.equal(changes().control_map[4],1);
          assert.equal($('menu-button').value,'4');
          assert.match($('guide-menu-button').textContent,/L3/);
          const quest=changes().control_map;
          change('control-profile',1);
          assert.equal(changes().control_profile,1);
          assert.deepEqual(changes().control_map,standard);
          assert.deepEqual(changes().control_other,quest);
          change('bind-0',13);
          assert.equal(changes().control_map[0],13);
          change('bind-11',12);
          assert.deepEqual(changes().control_map.slice(11),[12,11]);
          change('bind-7',10);
          assert.deepEqual(changes().control_map.slice(7,11),[10,8,9,7]);
          const saved=changes();
          $('control-reset').onclick();
          assert.deepEqual(changes().control_map,standard);
          $('control-undo').onclick();
          assert.deepEqual(changes(),saved);
          setControllerChoices(saved);
          assert.match($('guide-menu-button').textContent,/trackpad/i);
          assert.ok($('control-undo').disabled);
          change('control-profile',0);
          assert.deepEqual(changes().control_map,quest);
          assert.deepEqual(changes().control_other,saved.control_map);
          change('menu-button',2);
          assert.equal(changes().control_map[0],2);
          assert.equal(changes().control_map[2],4);
          setControllerChoices(saved);
          assert.deepEqual(changes(),saved);
          pt=true;
          setControllerChoices(saved);
          assert.match($('guide-menu-button').textContent,/direito/);
        """)

    def test_every_compatible_control_swap_round_trips_without_changes_to_the_other_profile(self):
        self.page("""
          for(const profile of [0,1]){
            setControllerChoices({...state,control_profile:profile});
            const before=changes();
            let swaps=0;
            for(let slot=0;slot<13;slot++){
              const possible=slot<7?[0,1,2,3,4,5,6,...(profile?[13]:[])]:slot<11?[7,8,9,10]:[11,12];
              const input=$('bind-'+slot);
              assert.deepEqual(input.options.map(o=>+o.value),possible);
              for(const source of possible){
                if (slot===source) continue;
                change('bind-'+slot,source);
                const edited=changes(), map=edited.control_map;
                assert.equal(map[slot],source);
                if (source<13) assert.equal(map[source],slot);
                assert.equal(new Set(map).size,13);
                assert.deepEqual(edited.control_other,before.control_other);
                assert.deepEqual(decodeControls(encodeControls(profile,map)),{profile,map});
                $('control-undo').onclick();
                assert.deepEqual(changes(),before);
                swaps++;
              }
            }
            assert.equal(swaps,profile?63:56);
          }
        """)

    def test_import_profile_from_preview_validates_before_applying_and_keeps_the_draft(self):
        self.page("""
          const input=$('control-file');
          async function load(data,size=1024) {
            input.files=[{text:async()=>JSON.stringify(data),size}];
            notice='';
            await input.onchange();
          }
          setControllerChoices(state);
          change('bind-3',4);
          const original=changes(), index=JSON.parse(encodeControls(1,originalControls()));
          index.schema='ds2vr.controls.preview.v1';
          const b=index.bindings;
          assert.equal(b.L_MenuButton,'/user/hand/left/input/trackpad/force');
          assert.equal(b.L_PrimaryButton,'/user/hand/left/input/a/click');
          b.L_MenuButton='/user/hand/right/input/trackpad/force';
          for (const invalid of [null,{}, {...index,schema:'v2'}, {...index,profile:'other'},
                {...index,bindings:{...b,L_MenuButton:b.R_PrimaryButton}},
                {...index,bindings:{...b,R_Trigger:b.R_Thumbstick,R_Thumbstick:b.R_Trigger}},
                {...index,bindings:{...b,L_MenuButton:'/user/hand/left/input/system/click'}}]){
            await load(invalid);
            assert.match(notice,/Cannot import/);
            assert.deepEqual(changes(),original);
          }
          await load(index,20000);
          assert.match(notice,/Cannot import/);
          assert.deepEqual(changes(),original);
          await load(index);
          assert.equal(changes().control_profile,1);
          assert.equal(changes().control_map[0],13);
          assert.deepEqual(changes().control_other,original.control_map);
          $('control-undo').onclick();
          assert.deepEqual(changes(),original);
          const pending=load(index);
          change('bind-0',2);
          await pending;
          assert.match(notice,/Settings changed/);
          assert.equal(changes().control_profile,0);
          assert.equal(changes().menu_button,2);
        """)

    def test_openxr_inputs_show_missing_actions_only_for_the_corresponding_profile(self):
        self.page("""
          const live=$('control-live');
          setControllerChoices({...state,control_inputs:-1});
          assert.equal(live.textContent,'');
          setControllerChoices({...state,control_inputs:8190});
          assert.match(live.textContent,/Left Menu → VR panel/);
          change('bind-0',3);
          assert.match(live.textContent,/Left Menu → Confirm/);
          assert.equal($('bind-row-3').dataset.missing,'true');
          change('control-profile',1);
          assert.equal(live.textContent,'');
          setControllerChoices({...state,control_profile:1,control_inputs:16384+8191});
          assert.match(live.textContent,/Touch/);
          assert.match($('guide-menu-button').textContent,/Left Menu/);
          change('bind-0',13);
          assert.match(live.textContent,/right trackpad → VR panel/);
          setControllerChoices({...state,control_profile:1,control_inputs:65535});
          assert.match(live.textContent,/All assigned/);
          assert.match($('guide-menu-button').textContent,/left trackpad/);
        """)

    def test_recovery_offers_a_spare_button_or_gesture_without_silently_applying_changes(self):
        self.page("""
          const offer=$('control-recover');
          setControllerChoices({...state,control_inputs:-1});
          assert.ok(offer.hidden);
          setControllerChoices({...state,control_inputs:8190});
          assert.equal(changes().control_map[0],0);
          assert.match(offer.textContent,/L3.*Menu/);
          assert.match($('control-effect').textContent,/sprint.*vehicle/);
          offer.onclick();
          assert.ok(offer.hidden);
          assert.equal(changes().control_map[0],1);
          assert.match($('control-warning').textContent,/unavailable/);
          $('control-undo').onclick();
          assert.equal(changes().control_map[0],0);
          setControllerChoices({...state,control_inputs:8191-8-2});
          assert.match(offer.textContent,/R3.*Confirm/);
          setControllerChoices({...state,control_inputs:65535-16,control_profile:1});
          assert.match(offer.textContent,/right trackpad.*Back/);
          offer.onclick();
          assert.equal(changes().control_map[4],13);
          assert.equal(changes().control_map[1],1);
          setControllerChoices({...state,control_inputs:8191-1-2-4});
          assert.ok(offer.hidden);
        """)

    def test_saved_guide_names_the_mapped_buttons_and_the_opposite_stick_for_the_dpad(self):
        page = (PLAYER / "player.html").read_text(encoding="utf-8")
        guide = page.split('id="guide"', 1)[1].split('id="search"', 1)[0]
        words = re.findall(r'<p data-pt="([^"]+)">([^<]+)</p>', guide)
        self.page("""
          const paragraphs=WORDS.map(([pt,en])=>({dataset:{pt,en}}));
          const query=document.querySelectorAll;
          document.querySelectorAll=key=>key.startsWith('#guide ')?paragraphs:query(key);
          const text=()=>paragraphs.map(p=>p.textContent).join(' ');
          const saved={...state,control_profile:1,control_map:[0,1,2,4,3,5,6,8,7,10,9,12,11]};
          setControllerChoices(saved);
          assert.match(text(),/press Right A/);
          assert.match(text(),/press Right B/);
          assert.match(text(),/Right Grip and tap Left B/);
          assert.match(text(),/left ear and move the right stick/);
          change('bind-4',4);
          assert.match(text(),/press Right A/);
          pt=true;
          setControllerChoices(saved);
          assert.match(text(),/feche com A direito/);
          assert.match(text(),/confirme com B direito/);
          assert.match(text(),/Grip direito e toque em B esquerdo/);
          assert.match(text(),/orelha esquerda e mova o analógico direito/);
        """.replace('WORDS', json.dumps(words)))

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
