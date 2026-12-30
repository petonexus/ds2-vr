"""Check the Player's gesture finder with the same row titles as the VR panel."""
import json
import re
import shutil
import subprocess
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PLAYER = ROOT / "tools/player"
NODE = shutil.which("node")


class PodGuide(unittest.TestCase):
    @unittest.skipUnless(NODE, "Player script needs Node")
    def test_pod_search_and_hand_position(self):
        script = (PLAYER / "player.js").read_text(encoding="utf-8")
        guide = script[script.index("function searchText("):script.index("$('search').oninput")]
        source = guide + """
          const assert=require('node:assert/strict');
          const node=(name,cls,text='')=>({name,textContent:text,dataset:{},children:[],
            append(...nodes){this.children.push(...nodes);for (const n of nodes) this.textContent+=n.textContent;}});
          const draw=label=>label, inputs={replaceChildren(...art){this.art=art;}};
          const articles=[], elements={'pod-inputs':inputs,search:{value:''},'no-match':{},'gestures':{
            replaceChildren(){articles.length=0;},append(item){articles.push(item);},
            querySelectorAll:tag=>tag==='article'?articles:[],
            querySelector:()=>articles.find(x=>!x.hidden)},'pod-guide':{showModal(){this.open=true;}}};
          let loadingGuide=0, pt=false;
          const $=id=>elements[id], t=(en,br)=>pt?br:en, say=assert.fail, explain=e=>e;
          const api=async()=>({controls:[
            {title:'Backpack',text:t('Straps','Você pode segurar as alças'),art:[]},
            {title:t('Pod on the chest','Cápsula no peito'),text:'...',pod:true,art:['pod','left','right']}]});
          (async()=>{
            for (pt of [false,true]){
              await showGuide();
              assert.deepEqual(inputs.art,['left','right']);
              for(const value of ['pod','CÁPSULA','capsula','BB pod']){
                $('search').value=value;
                search();
                assert.deepEqual(articles.map(x=>x.hidden),[true,false]);
              }
              const button=articles[1].children.flatMap(n=>n.children).find(n=>n.name==='button');
              assert.equal(button.textContent,t('View hand position','Ver posição das mãos'));
              $('pod-guide').open=false;
              button.onclick();
              assert.ok($('pod-guide').open);
            }
          })();
        """
        result = subprocess.run([NODE], input=source, capture_output=True, encoding="utf-8", timeout=10)
        self.assertEqual(result.returncode, 0, result.stderr)


class WheelGuide(unittest.TestCase):
    def test_open_then_select_in_both_languages(self):
        page = (PLAYER / "player.html").read_text(encoding="utf-8")
        guide = page.split('id="guide"', 1)[1].split('id="search"', 1)[0]
        pt, en = (" ".join(parts) for parts in zip(*re.findall(r'<p data-pt="([^"]+)">([^<]+)</p>', guide)))
        for text, steps in (
            (en, ("Grips", "triggers", "left wrist", "right stick", "Weapons", "Tools", "Actions",
                  "center", "right Grip", "Y", "left Grip", "Y", "Replay")),
            (pt, ("Grips", "gatilhos", "pulso esquerdo", "analógico direito", "Armas", "Ferramentas", "Ações",
                  "centro", "Grip direito", "Y", "Grip esquerdo", "Y", "Repetir")),
        ):
            for step in steps:
                self.assertIn(step, text)
                text = text.split(step, 1)[1]

    @unittest.skipUnless(NODE, "Player script needs Node")
    def test_wheel_search_shows_open_select_and_shortcut(self):
        script = (PLAYER / "player.js").read_text(encoding="utf-8")
        search = script[script.index("function searchText("):script.index("async function showGuide(")]
        table = (ROOT / "docs/LIVE.md").read_text(encoding="utf-8")
        copy = (ROOT / "src/ds2/panel_copy.cpp").read_text(encoding="utf-8")
        en = dict(re.findall(r"^\| ([^|]+) \| ([^|]+) \|", table, re.M))
        pt = {key: [name, text] for key, name, text in re.findall(r'\{"([^"]+)", \{"([^"]+)", "([^"]+)"', copy)}
        keys = ("Left wrist", "Wheel of items", "Left Y", "Right ear")
        for rows, terms in (
            ([[key, en[key]] for key in keys], ["radial", "weapon wheel", "Item Wheel"]),
            ([pt[key] for key in keys], ["radial", "menu radial", "roda de armas", "roda de itens"]),
        ):
            source = f"const rows={json.dumps(rows)}, terms={json.dumps(terms)};\n" + search + """
              const assert = require('node:assert/strict');
              const articles = rows.map(([title, text])=>({textContent:title+text,
                querySelector:()=>({textContent:title})}));
              const elements = {search:{}, 'no-match':{}, gestures:{
                querySelectorAll:tag=>tag==='article'?articles:[],
                querySelector:()=>articles.find(item=>!item.hidden)}};
              const $=key=>elements[key];
              for(const term of [...terms, 'xyz', '']){
                $('search').value=term;
                search();
                const expected=term==='xyz'?0:term?3:4;
                assert.deepEqual(articles.filter(item=>!item.hidden),articles.slice(0,expected),term);
                assert.equal($('no-match').hidden,expected>0);
              }
            """
            result = subprocess.run([NODE], input=source, capture_output=True, encoding="utf-8", timeout=10)
            self.assertEqual(result.returncode, 0, result.stderr)
