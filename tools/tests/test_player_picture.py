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
            focus(){this.focused=true;}, select(){this.selected=true;}, scrollIntoView(){this.scrolled=true;},
            add(o){this.options.push(o);}, replaceChildren(...nodes){this.options=nodes;},
            get selectedOptions(){return this.options.filter(o=>o.value===this.value);}};
          let selected='home', copied='';
          const tab=name=>selected=name;
          Object.defineProperty(globalThis,'navigator',{value:{clipboard:{writeText:async text=>{copied=text;}}}});
          const levels=$('graphics-level');
          ['Low','Medium','High'].forEach((name,i)=>levels.add(new Option(name,String(i))));
          levels.add({disabled:true,textContent:'Custom',value:'custom'});
          const fields=FIELDS.map($);
          const rows=RATES.map(([hz,factor])=>({dataset:{hz,factor},children:[{},{}],classList:{toggle(){}}}));
          const document={documentElement:{lang:'en'},querySelectorAll:selector=>
            selector.startsWith('#graphics-fields')?fields:selector.startsWith('#rate-help')?rows:[]};
          const closePreview=()=>{}, actions=()=>{}, image=()=>ratePreview($('frames').value==='0');
          const select=(id,value)=>$(id).dataset.value=String(value);
          const clearReportConsent=()=>{}, measurement=()=>{};
          let poll, reply, notice;
          const say=message=>notice=message;
          const setInterval=fn=>poll=fn, api=async action=>{assert.equal(action,'busy');return reply;};
        """.replace("FIELDS", json.dumps(fields)).replace("RATES", json.dumps(rates))
        for start, end in [
            ("function edit()", "function select("),
            ("const scaleKey =", "function image()"),
            ("function blocked(", "function calibrationReason("),
            ("function changes()", "const operations ="),
            ("$('triple').onchange=", "$('rate-advanced').ontoggle="),
            ("function stereoDiagnosis(", "function clearReportConsent("),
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

    def test_last_picture_distinguishes_the_pico_ceiling_from_manual_scale(self):
        self.page("""
          const pair={eye_width:1792,eye_height:2016,drawn_width:1072,drawn_height:1208};
          const before=changes();
          for(pt of [false,true]){
            const line=lastResolution({...pair,last_pico_limit:60});
            assert.match(line,/2144 × 1208/);
            assert.match(line,/1792 × 2016/);
            assert.ok(line.includes(pt?'Limite temporário do PICO':'Temporary PICO limit'));
            assert.match(line,/60%/);
            for(const value of [undefined,0,true,55,'60']) assert.doesNotMatch(lastResolution({...pair,last_pico_limit:value}),/PICO/);
            assert.doesNotMatch(lastResolution({last_pico_limit:60}),/PICO/);
          }
          pt=false;
          assert.deepEqual(changes(),before);
        """)

    def test_native_input_confirmation_tracks_the_session_without_changing_the_draft(self):
        self.page("""
          const before=changes();
          dirty=true;
          Object.assign(state,{running:true,game_detected:true});
          for(const value of [true,false,true,undefined,null,1,'true']){
            reply={running:true,game_detected:true,last_native_input:value};
            await poll();
            assert.equal($('native-input').hidden,value!==true);
          }
          stereoDiagnosis({last_native_input:true});
          assert.equal($('native-input').hidden,false);
          stereoDiagnosis({opening:true,game_detected:false,last_native_input:true});
          assert.equal($('native-input').hidden,true);
          assert.deepEqual(changes(),before);
          assert.ok(dirty);
        """)
        html = (PLAYER / "player.html").read_text(encoding="utf-8")
        status = html.split('id="last-resolution"', 1)[1].split('id="limit-title"', 1)[0]
        self.assertRegex(status, r'id="native-input"[^>]*hidden')
        for label in ("Native input confirmed", "dynamic resolution was off",
                      "Entrada nativa confirmada", "resolução dinâmica do jogo estava desligada"):
            self.assertIn(label, status)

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
          assert.match(text(),/tap Left A when marking/);
          assert.match(text(),/left ear and move the right stick/);
          change('bind-4',4);
          assert.match(text(),/press Right A/);
          pt=true;
          setControllerChoices(saved);
          assert.match(text(),/feche com A direito/);
          assert.match(text(),/confirme com B direito/);
          assert.match(text(),/Grip direito e toque em B esquerdo/);
          assert.match(text(),/toque em A esquerdo quando puder marcar/);
          assert.match(text(),/orelha esquerda e mova o analógico direito/);
          setControllerChoices({...saved,control_profile:0,control_map:swapControl(originalControls(),5,4)});
          assert.match(text(),/toque em B direito quando puder marcar/);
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

    def test_stereo_notice_opens_a_local_preview_and_copies_only_confirmed_details(self):
        html = (PLAYER / "player.html").read_text(encoding="utf-8")
        for label in ("Copiar diagnóstico para IA", "Copy diagnosis for AI"):
            self.assertIn(label, html.split('id="issues"', 1)[1].split('id="about"', 1)[0])
        self.page("""
          const issue={phase:'start',reason:'dynamic',ms:4501,recovered:false,raw:'PRIVATE'};
          Object.assign(state,{running:true,game_detected:true,hz:72,game:'PRIVATE'});
          const draft=changes();
          dirty=true;
          reply={running:true,game_detected:true,hz:72,stereo_issue:issue};
          await poll();
          assert.equal($('stereo-home').hidden,false);
          assert.match($('stereo-summary').textContent,/Current session/);
          assert.match($('stereo-reason').textContent,/dynamic resolution/i);
          assert.match($('stereo-test').textContent,/Player.*Dynamic Resolution Scaling.*without the mod/);
          $('stereo-see').onclick();
          assert.equal(selected,'issues');
          assert.ok($('stereo-title').focused);
          assert.equal(copied,'');
          await $('stereo-copy').onclick();
          assert.equal(copied,$('stereo-text').value);
          for(const word of ['72 Hz','4501 ms','start','dynamic','recovery unconfirmed']) assert.ok(copied.includes(word),word);
          assert.doesNotMatch(copied,/PRIVATE|FPS|PICO/);
          assert.deepEqual(changes(),draft);
          pt=true;
          await poll();
          assert.match($('stereo-test').textContent,/Player.*resolução dinâmica.*sem o mod/);
          reply.stereo_issue={...issue,recovered:true};
          await poll();
          assert.match($('stereo-summary').textContent,/Sessão atual.*iniciou com atraso/);
          assert.equal($('stereo-test').hidden,true);
          assert.equal($('stereo-result').textContent,'');
          await $('stereo-copy').onclick();
          assert.match(copied,/recuperação confirmada/);
          assert.doesNotMatch(copied,/Teste sugerido|Desative/);
        """)

    def test_shared_dlss_warns_about_the_image_without_claiming_stereo_failed(self):
        self.page(r"""
          const issue={phase:'image',reason:'shared_dlss',ms:0,recovered:false,raw:'PRIVATE'};
          stereoDiagnosis({game_detected:true,hz:72,stereo_issue:issue});
          assert.match($('stereo-summary').textContent,/Current session.*image/i);
          assert.match($('stereo-test').textContent,/one eye/i);
          await $('stereo-copy').onclick();
          assert.match(copied,/image\/shared_dlss.*72 Hz/);
          assert.match(copied,/both eyes/i);
          assert.ok(copied.includes('Suggested test · '+$('stereo-test').textContent));
          assert.doesNotMatch(copied,/PRIVATE|PICO|corrupt|did not start|startup|0 ms|second_eye/i);
          pt=true;
          stereoDiagnosis({stereo_issue:issue});
          assert.match($('stereo-summary').textContent,/Última sessão.*imagem/i);
          assert.match($('stereo-test').textContent,/um olho/i);
          await $('stereo-copy').onclick();
          assert.match(copied,/DLSS.*dois olhos/);
          assert.ok(copied.includes('Teste sugerido · '+$('stereo-test').textContent));
          assert.doesNotMatch(copied,/PRIVATE|PICO|corromp|não iniciou|abertura|segundo olho/i);
          for (const bad of [{phase:'start'},{phase:'return',ms:4000},{reason:'waiting'},{ms:4000},{recovered:true}]) {
            stereoDiagnosis({stereo_issue:{...issue,...bad}});
            assert.ok($('stereo-home').hidden && $('stereo-details').hidden);
            assert.equal($('stereo-text').value,'');
          }
        """)

    def test_fsr_stop_is_final_bilingual_and_copies_only_the_closed_code(self):
        self.page(r"""
          const issue={phase:'fsr',reason:'memory',ms:0,recovered:false,raw:'PRIVATE'};
          const draft=changes();
          Object.assign(state,{running:true,game_detected:true,hz:72});
          reply={running:true,game_detected:true,hz:72,stereo_issue:{phase:'return',reason:'stalled',ms:4050,recovered:true}};
          await poll();
          assert.equal($('stereo-home').className,'recovered');
          reply.stereo_issue=issue;
          await poll();
          assert.equal($('stereo-home').className,'');
          assert.match($('stereo-summary').textContent,/Current session.*VR stopped.*FSR/);
          assert.match($('stereo-reason').textContent,/confirm.*video memory/);
          await $('stereo-copy').onclick();
          assert.match(copied,/fsr\/memory.*72 Hz/);
          for(const [reason,en,br] of [
            ['adapter',/graphics cards/,/placas de vídeo/],['protect',/protect/,/proteger/],
            ['card_lost',/original graphics card/,/placa de vídeo original/],
            ['second_eye',/second eye/,/segundo olho/],
            ['setup',/prepare/,/preparar/],['memory',/video memory/,/memória de vídeo/],
            ['pairs',/both eyes/,/dois olhos/],['restore',/restor/,/restaur/],['teardown',/shut down/,/encerr/]
          ]) {
            for(pt of [false,true]) {
              stereoDiagnosis({stereo_issue:{...issue,reason}});
              assert.match($('stereo-summary').textContent,pt?/Última sessão.*VR.*FSR/:/Last session.*VR stopped.*FSR/);
              assert.match($('stereo-reason').textContent,pt?br:en);
              assert.ok(!$('stereo-test').hidden && $('stereo-test').textContent);
              await $('stereo-copy').onclick();
              assert.equal(copied,$('stereo-text').value);
              assert.ok(copied.includes('fsr/'+reason));
              assert.ok(copied.includes((pt?'Teste sugerido · ':'Suggested test · ')+$('stereo-test').textContent));
              assert.doesNotMatch(copied,/PRIVATE|0 ms|abertura|startup|recuper|recover|PICO|DLSS|60%|15 (s|seconds)/i);
            }
          }
          for(const bad of [{reason:'constructor'},{reason:'memory PRIVATE'},{reason:['memory']},{reason:'waiting'},
                            {reason:'shared_dlss'},{phase:'return',ms:4200},{phase:'image'},{ms:5000},{recovered:true}]) {
            stereoDiagnosis({stereo_issue:{...issue,...bad}});
            assert.ok($('stereo-home').hidden && $('stereo-details').hidden);
            assert.equal($('stereo-text').value,'');
          }
          assert.deepEqual(changes(),draft);
        """)

    def test_reduced_input_does_not_identify_a_menu_method_or_change_the_player_scale(self):
        self.page(r"""
          const issue={phase:'start',reason:'input_scale',ms:4150,recovered:false};
          for (pt of [false,true]) {
            stereoDiagnosis({stereo_issue:issue});
            assert.match($('stereo-reason').textContent,pt?/escala.*jogo/i:/game.*scale/i);
            assert.match($('stereo-test').textContent,pt?/Mantenha.*Player/:/Keep.*Player/);
            await $('stereo-copy').onclick();
            assert.match(copied,/start\/input_scale/);
            assert.ok(copied.includes($('stereo-test').textContent));
            assert.doesNotMatch(copied,/DLSS|PICO|FSR|50%|80%/i);
            stereoDiagnosis({stereo_issue:{...issue,recovered:true}});
            assert.ok($('stereo-test').hidden);
            assert.doesNotMatch($('stereo-text').value,/Suggested test|Teste sugerido/);
          }
        """)

    def test_stereo_last_session_reasons_manual_copy_and_poll_reset(self):
        self.page(r"""
          pt=true;
          const issue={phase:'return',reason:'waiting',ms:5250,recovered:false};
          const last={hz:90,stereo_issue:issue};
          stereoDiagnosis(last);
          assert.match($('stereo-summary').textContent,/Última sessão.*não voltou/);
          assert.match($('stereo-reason').textContent,/causa/i);
          navigator.clipboard.writeText=async()=>{throw Error('PRIVATE');};
          await $('stereo-copy').onclick();
          assert.ok($('stereo-preview').open && $('stereo-text').selected && $('stereo-text').scrolled);
          assert.match($('stereo-result').textContent,/Ctrl\+C/);
          assert.doesNotMatch($('stereo-text').value,/PRIVATE|dinâmica/i);
          stereoDiagnosis(last);
          assert.match($('stereo-result').textContent,/Ctrl\+C/);
          stereoDiagnosis({hz:0,stereo_issue:{...issue,phase:'start',reason:'second_eye',ms:0}});
          assert.match($('stereo-text').value,/start\/second_eye/);
          assert.doesNotMatch($('stereo-text').value,/Hz|0 ms/);
          stereoDiagnosis({stereo_issue:{...issue,reason:'pico_scale'}});
          assert.match($('stereo-text').value,/PICO/);
          assert.match($('stereo-reason').textContent,/troca.*estéreo/i);
          assert.doesNotMatch($('stereo-reason').textContent,/precisa.*100%/i);
          assert.match($('stereo-text').value,/100%/);
          assert.match($('stereo-test').textContent,/Player/);
          assert.match($('stereo-test').textContent,/100%/);
          assert.doesNotMatch($('stereo-text').value,/resolução dinâmica/i);
          for (const reason of ['viewport','sample','profile','stalled']) {
            stereoDiagnosis({hz:251,stereo_issue:{...issue,reason}});
            assert.ok($('stereo-reason').textContent && $('stereo-test').textContent);
            assert.ok($('stereo-text').value.includes(reason));
            assert.doesNotMatch($('stereo-text').value,/Hz|dinâmica/i);
          }
          for (const bad of [{reason:'PRIVATE'},{reason:'constructor'},{phase:'PRIVATE'},{reason:['waiting']},
                             {ms:-1},{ms:0},{ms:3.5},{ms:86400001},{recovered:1}]) {
            stereoDiagnosis({...last,stereo_issue:{...issue,...bad}});
            assert.ok($('stereo-home').hidden && $('stereo-details').hidden);
            assert.equal($('stereo-text').value,'');
          }
          stereoDiagnosis(last);
          stereoDiagnosis({...last,opening:true,game_detected:false});
          assert.ok($('stereo-home').hidden);
          stereoDiagnosis(last);
          reply={stereo_issue:null};
          await poll();
          assert.equal($('stereo-text').value,'');
          assert.ok($('stereo-home').hidden && $('stereo-details').hidden);
        """)
