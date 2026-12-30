"""Drive the real loopback server and resources with a local stand-in for Steam, no Python on the launcher's PATH."""
import ctypes
import hashlib
import http.client
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
from urllib.parse import urlsplit


def navigation_and_actions(page):
    # Check the packaged resources. Text replacement on a translated parent would also erase its icon.
    for key in ("home", "picture", "comfort", "bindings", "guide", "issues", "about"):
        assert page.count(f'data-view="{key}"') == 1
        assert page.count(f'id="{key}"') == 1
    assert 'id="quicklanguage"' not in page and page.count('id="language"') == 1
    actions = ("install", "play", "save", "discard", "remove", "recheck", "measure", "browse", "prepare", "report")
    for tag, body in re.findall(r'(<button\b[^>]*>)(.*?)</button>', page, re.S):
        if 'data-view=' not in tag and not any(f'id="{key}"' in tag for key in actions):
            continue
        assert 'data-pt=' not in tag and re.search(r'<span data-pt="[^"]+">[^<]+</span>', body), tag
        assert re.search(r'<svg\b[^>]*aria-hidden="true"', body), f"missing decorative icon on {tag}"
    for href in re.findall(r'<use\b[^>]*\bhref="([^"]+)"', page):
        assert href.startswith("#") and page.count(f'id="{href[1:]}"') == 1, f"missing local symbol {href}"

    # Move reference material out of the way without hiding launch, consent or save information.
    home = page.split('id="home"', 1)[1].split('id="picture"', 1)[0]
    guide = page.split('id="guide"', 1)[1].split('id="issues"', 1)[0]
    for section, notes, visible in (
        (home, ("120 Hz", "DLSS Swapper"), ("location", "saves-status", "path-recovery", "measure-progress",
                                           "vr-controller-compatibility", "controller-help", "menu-button", "menu-button-help")),
        (guide, ("Final Preparations", "Delivery terminal"), ("search",)),
    ):
        compact = re.sub(r'<details\b(?![^>]*\bopen\b).*?</details>', '', section, flags=re.S)
        for note in notes:
            assert note in section and note not in compact, note
        for field in visible:
            assert f'id="{field}"' in compact, field


def report_guidance(page):
    # The newest retained fault can be older than the latest session. Opening the form does not create a ZIP.
    notice = page.split('id="fault"', 1)[1].split("</div>", 1)[0]
    assert "previous session" not in notice and "sessão anterior" not in notice
    button = notice.split('id="see"', 1)[1].split("</button>", 1)[0]
    assert "Prepare report" in button and "Preparar relatório" in button
    form = page.split('id="issues"', 1)[1].split('id="about"', 1)[0]
    for phrase in ("latest fault", "falha mais recente", "redacted or omitted", "mascarada ou omitida",
                   "control registers", "registradores de controle"):
        assert phrase in form, phrase
    for option in ("hands", "memory"):
        checkbox = re.search(rf'<input [^>]*id="{option}"[^>]*>', form)
        assert checkbox and 'type="checkbox"' in checkbox[0] and "checked" not in checkbox[0]
    for phrase in ("select English again", "escolha português de novo"):
        assert phrase in page, phrase


def picture_and_controls(page):
    # Keep the menu order and the names used by the in-game panel in both languages.
    forms = page.split('id="forms"', 1)[1].split("</div>", 1)[0]
    assert re.findall(r'<span data-pt="([^"]+)">([^<]+)</span>', forms) == [
        ("Balanced", "Balanced"), ("Quality", "Quality"), ("Performance", "Performance"),
    ]
    modes = page.split('id="frames"', 1)[1].split("</select>", 1)[0]
    assert re.findall(r'<option value="(\d+)"', modes) == ["0", "1"]
    for hint in ("Native Framegen", "Nativo sem Framegen", "Native without Framegen", 'id="resolution"',
                 'id="last-resolution"', "Escala de renderização", "Render scale", "1792 × 2016",
                 "Giro contínuo", "Giro em passos", "Smooth turn", "Snap turn",
                 "lista principal do terminal", "main list at a delivery terminal", "Preparações finais",
                 "Final Preparations", "Sair", "Exit", "à orelha", "left ear", "embalagem", "conteúdo",
                 "spray", "contents", "OFXRBridgeTray.exe", "Enable", "Disable", "F6", "DS2.exe", "legacy_ofxr"):
        assert hint in page, hint
    help_section = page.split('class="guide-tips"', 1)[1].split("</details>", 1)[0]
    for phrase in ("mapa interativo", "interactive map", "prévia", "map preview", "D-pad",
                   "Grip esquerdo", "left Grip", "Bússola no veículo", "Vehicle compass",
                   "distâncias e marcações", "distances and markers", "Visor completo no veículo", "Full vehicle visor"):
        assert phrase in help_section, phrase
    comfort = page.split('id="comfort"', 1)[1].split('id="guide"', 1)[0]
    vehicle_groups = [keys.split() for keys in re.findall(r'data-keys="([^"]+)"', comfort) if "vehicle_visor" in keys]
    assert len(vehicle_groups) == 1 and "truck_seat_cm" in vehicle_groups[0]
    for symbol in ("map", "compass", "panel"):
        assert f'href="#i-{symbol}"' in help_section and page.count(f'id="i-{symbol}"') == 1
    for retired in ('id="ofxr"', "Locate OFXR", "Localizar OFXR", "external-amd", "Crisper middle", "Sharper all over",
                    "Centro nítido", "Tudo reforçado", "Automatic (mod)", "Automático do mod"):
        assert retired not in page, retired
    for hint in ("Calibrate picture", "Calibrar imagem", "Play now", "Jogar agora", "Apply suggestion",
                 "Aplicar sugestão", "Keep current settings", "Manter ajuste atual", "measure-apply", "measure-keep",
                 "measure-save", "measure-simulator", 'id="measure-progress"', "170", "80%", "100%"):
        assert hint in page, hint
    for hint in ('id="layer-warning"', "external-frames", "frame_warning", "AMD FSR", "even if the DS2 profile is off",
                 "mesmo com o perfil do DS2 desligado", "tab('home')"):
        assert hint in page, hint
    saves = page.split("$('saves-status').textContent=", 1)[1].split("$('card').textContent=", 1)[0]
    for phrase in ("Only local metadata is available", "No saved progress found",
                   "Apenas os metadados locais estão disponíveis", "Nenhum progresso salvo foi encontrado"):
        assert phrase in saves, phrase
    capability = page.split("$('capability').textContent=", 1)[1].split("$('fsr').hidden", 1)[0]
    for words in ("Radeon hardware is untested", "without the mod", "graphics settings",
                  "Ainda não testamos em uma Radeon", "sem o mod", "opções gráficas",
                  "Video memory unknown", "Memória de vídeo desconhecida", "RTX 4080 SUPER", "Start with Light", "Comece em Leve",
                  "GPU detection failed", "Falha ao identificar a GPU", "Detected GPU unsupported", "Placa detectada sem suporte"):
        assert words in capability, words
    notice = page.split("$('size-note').textContent=", 1)[1].split("function blocked", 1)[0]
    for words in ("AMD FSR uses a fixed 80%", "No AMD FSR, a escala é fixa em 80%",
                  "If OFXR loads", "Se o OFXR carregar", "1792 × 2016"):
        assert words in notice, words
    picture = page.split('id="picture"', 1)[1].split('id="comfort"', 1)[0]
    profiles = picture.split('id="forms"', 1)[1].split("</div>", 1)[0]
    fast = profiles.split('data-pt="Performance"', 1)[1]
    assert 'One Eye experimental' in fast and 'Experimental One Eye' in fast, "Performance is the experimental profile"
    for words in ("Reconstrói a outra vista", "Reconstructs the other view",
                  "Se falhar, 2 vistas exigem mais da GPU", "If it fails, 2 views raise GPU load"):
        assert words in fast, words
    assert "Configuração por olho" in picture and "Configured per eye" in picture
    assert picture.index('id="resolution"') < picture.index('id="saved-profile"') < picture.index('id="last-resolution"')
    # Keep the configured estimate and the output cap distinct from each other and from recorded sizes.
    sizes = picture.split('id="resolution"', 1)[1].split('id="saved-profile"', 1)[0]
    for label in ("Estimated render", "Renderização estimada", "Output limit", "Limite de saída",
                  "One Eye can render a wider image", "One Eye pode renderizar uma imagem mais larga"):
        assert label in sizes, label
    assert sizes.index('id="drawnpixels"') < sizes.index('id="eyepixels"')
    preview, saved = page.split("$('saved-profile').textContent=", 1)
    preview = preview.split('function image() {', 1)[1]
    assert "Number.isInteger(index)" in preview and ".firstElementChild" not in preview
    saved = saved.split(';', 1)[0]
    for word in ("Saved profile", "Perfil salvo", "state.picture", "state.frames", "state.revision!=='absent'",
                 "Native without Framegen", "Nativo sem Framegen"):
        assert word in saved, word
    assert "dataset.value" not in saved, "a preview cannot replace the saved preference"
    assert "$('last-resolution').textContent=lastResolution(state);" in page
    last = page.split('function lastResolution(data) {', 1)[1].split('let scales;', 1)[0]
    assert "Last session" in last and "Última sessão" in last and "profile" not in last and "One Eye" not in last
    assert "Temporary PICO limit" in last and "Limite temporário do PICO" in last and "last_pico_limit===60" in last
    assert 'experimental' not in profiles.split('data-pt="Performance"', 1)[0].lower()
    # Scaling belongs with the output limit, separately from frame generation.
    assert picture.index('id="native-rate"') < picture.index('id="pixels"') < picture.index('id="scale-row"')
    scale = re.search(r'<input [^>]*id="scale"[^>]*>', picture)[0]
    for attr in ('min="50"', 'max="100"', 'step="5"'):
        assert attr in scale
    for target in ('preferred-hz', 'multiplier', 'triple', 'rate-summary'):
        assert picture.count(f'id="{target}"') == 1
    choices = re.findall(r'data-hz="(\d+)" data-factor="(\d+)"', page)
    assert sorted(choices) == sorted([("72", "2"), ("72", "3"), ("80", "3"), ("80", "4"), ("90", "3"), ("120", "4")])
    for target in ("ultra", "graphics-advanced", "graphics-level", "graphics-fields", "ultra-reset", "quad80",
                   "picture-presets", "intermediate"):
        assert picture.count(f'id="{target}"') == 1, target
    presets = picture.split('id="picture-presets"', 1)[1].split('</div>', 1)[0]
    assert presets.index('id="ultra-reset"') < presets.index('id="intermediate"')
    assert 'data-pt="Intermediário">Intermediate</span>' in presets
    assert picture.index('id="pixels"') < picture.index('id="quality"')
    guide = picture.split('<details id="ofxr-guide">', 1)[1].split("</details>", 1)[0]
    assert "OFXRBridgeTray.exe" in guide and "F6" in guide and 'id="bridge"' not in guide
    for hint in ("Native without Framegen", "Nativo sem Framegen", "OpticalFlow with FidelityFX",
                 "OpticalFlow com FidelityFX", "Radeon hardware", "testada em uma Radeon"):
        assert hint in guide, hint
    for hint in ('id="preset-preview"', 'id="preset-save"', 'id="preset-cancel"', "Immersive", "Imersivo",
                 "Save selected changes", "Salvar mudanças marcadas", "DLSS Swapper", "310.9.16", "Default"):
        assert hint in page, hint
    footer = page.split("<footer>", 1)[1].split("</footer>", 1)[0]
    for hint in ('id="discard"', "Discard changes", "Descartar alterações", 'id="save"', 'id="install"'):
        assert hint in footer, hint
    for target in ("message", "steam-timeout", "blocker", "calibration-title"):
        tag = re.search(rf'<[^>]*id="{target}"[^>]*>', page)
        assert tag and 'tabindex="-1"' in tag[0], "a safe landing for keyboard focus after a button disappears"
    for hint in ("event.repeat", "Enter", "document.activeElement", "Version supported.", "Versão compatível."):
        assert hint in page, hint
    assert "ready for installation" not in page and "pronto para a instalação" not in page
    home = page.split('id="home"', 1)[1].split('id="picture"', 1)[0]
    for item in ("R48 · Alpha 3.1", "Back up your saves", "cópia dos saves", "choice text", "texto das escolhas",
                 "Picture → Show FPS in VR", "Imagem → Mostrar FPS em VR",
                 'id="menu-guide"'):
        assert item in home, item
    shaders = home.split('id="shaders"', 1)[1].split("</section>", 1)[0]
    for hint in ('id="prepare"', "opens the game in VR", "O jogo abre em VR", "driver update", "atualização do driver",
                 "brief pause the first time", "primeira passagem por uma área"):
        assert hint in shaders, hint
    controller_help = home.split('id="controllers"', 1)[1].split('id="headset-help"', 1)[0]
    toggle = re.search(r'<input [^>]*id="vr-controller-compatibility"[^>]*>', controller_help)
    assert toggle and 'type="checkbox"' in toggle[0] and 'checked' in toggle[0]
    for hint in ('VR Controller Compatibility', 'Compatibilidade dos controles VR', 'On by default', 'Ativada por padrão',
                 'off in Alpha 2.4', 'desligada na Alpha 2.4', 'restart the game', 'reabra o jogo'):
        assert hint in controller_help, hint
    menu = controller_help.split('id="menu-button"', 1)[1].split('</select>', 1)[0]
    assert 'aria-describedby="menu-button-help"' in menu
    assert re.findall(r'<option value="(\d+)" data-pt="([^"]+)">([^<]+)</option>', menu) == [
        ("0", "Menu esquerdo (padrão)", "Left Menu (default)"),
        ("1", "Clique no analógico esquerdo (L3)", "Left stick click (L3)"),
        ("2", "Clique no analógico direito (R3)", "Right stick click (R3)"),
    ]
    menu_help = page.split('id="menu-tip"', 1)[1].split("</div>", 1)[0]
    for hint in ("flat picture", "imagem plana", "stick centered", "analógico centralizado", "without Grip", "sem apertar o Grip"):
        assert hint in menu_help, hint
    assert "cannot restore the text" not in page and "não recupera o texto" not in page
    assert 'aria-describedby="message blocker"' in re.search(r'<button id="recheck"[^>]*>', footer)[0]
    for hint in ("$('install').hidden=installed || previous || dirty", "$('play').hidden=!installed || dirty",
                 "$('discard').hidden=!dirty", "Changes discarded", "Alterações descartadas"):
        assert hint in page, hint
    for hint in ('id="steam-timeout"', "launch_timeout", "within 2 minutes", "em 2 minutos"):
        assert hint in page, hint
    for hint in ("launch-timeout", "Calibration did not start in time", "A calibração não começou a tempo",
                 "If the game opens later, close it before trying again.",
                 "Se o jogo abrir mais tarde, feche-o antes de tentar de novo."):
        assert hint in page, hint
    for hint in ("measure-cancel-failed", "Could not confirm cancellation", "Não foi possível confirmar o cancelamento"):
        assert hint in page, hint
    for hint in ("game_detected", "launch_ended", "Request sent to Windows", "Pedido enviado ao Windows",
                 "Game detected", "Jogo detectado", "Game unconfirmed", "Jogo não confirmado",
                 "Check VR in the headset", "Confira o VR no visor", "Open Steam", "Abra o Steam"):
        assert hint in page, hint
    for claim in ("Steam has the request", "O Steam recebeu o pedido", "Settings are available in VR.",
                  "Ajustes disponíveis no VR.", "Steam is still opening", "O Steam ainda está abrindo"):
        assert claim not in page, claim
    first = page.split('id="guide"', 1)[1].split('class="guide-tips"', 1)[0]
    steps = re.findall(r'<p data-pt="([^"]+)">([^<]+)</p>', first)
    assert steps, "first steps in both languages"
    pt, en = (" ".join(column) for column in zip(*steps))
    assert 'id="menu-tip" tabindex="-1"' in first
    for text, phrases in ((en, ("Center the left stick", "left ear", "D-pad", "No Grip")),
                          (pt, ("Solte o analógico", "orelha esquerda", "D-pad", "Não precisa apertar o Grip"))):
        assert all(phrase in text for phrase in phrases), text
    for phrase in ("RTX 4080 SUPER", "No minimum GPU", "GPU mínima", "RTX 5070", "Radeon", "Intel",
                   "real-time scenes", "cenas em tempo real", "Review the ZIP", "Revise o ZIP"):
        assert phrase in page, phrase
    for text, hints in (
        (pt, ("Guia", "gatilho direito", "Ajustes → Centralizar", "Centralizado", "B",
              "Conforto → Altura da câmera", "Menu", "quarto", "cena")),
        (en, ("Guide", "right trigger", "Settings → Recenter", "Recentered", "B",
              "Comfort → Camera height", "Menu", "room", "cutscene")),
    ):
        for hint in hints:
            assert hint in text, hint
        assert text.index(hints[2]) < text.index(hints[3]) < text.index(" B"), "confirm before closing"
    issues = page.split('id="issues"', 1)[1].split('id="record"', 1)[0]
    for path in ("Ajustes → Relatório → Marcar problema agora", "Settings → Report → Mark problem now"):
        assert path in issues, path
    assert "Básico" not in issues and "Basic" not in issues
    for hint in ("Detailed recording on next launch", "Gravação detalhada na próxima abertura"):
        assert hint in issues, "the launcher reads a future preference, not live recording status"
    recording = page.split('id="record"', 1)[1].split("</section>", 1)[0]
    for hint in ('aria-describedby="record-help record-files"', 'id="record-help"', 'id="record-files"',
                 "Next session applies once", "Próxima sessão vale uma vez", "current session", "sessão atual",
                 "up to 200 MB", "até 200 MB", "hand movements", "movimentos das mãos"):
        assert hint in recording, hint
    for hint in ("Recording preference saved for the next launch.", "Opção de gravação salva para a próxima abertura."):
        assert hint in page, hint
    for hint in ("VR panel stops the measurement", "painel de VR interrompe a medição"):
        assert hint in page, hint


def branding(page, icon):
    # Comparing the actual served pixels catches a stale Windows resource after changing only the icon source.
    reserved, kind, count = struct.unpack_from("<HHH", icon)
    assert (reserved, kind, count) == (0, 1, 10)
    for index, size in enumerate((16, 20, 24, 32, 40, 48, 64, 96, 128, 256)):
        width, height, _, _, planes, bits, length, offset = struct.unpack_from("<BBBBHHII", icon, 6 + 16*index)
        assert (width or 256, height or 256, planes, bits) == (size, size, 1, 32)
        assert offset + length <= len(icon) and struct.unpack_from("<Iii", icon, offset) == (40, size, size*2)
        pixels = icon[offset+40:offset+40+4*size*size]
        assert 0 in pixels[3::4] and 255 in pixels[3::4]
        if size == 64:
            # Seated Capybud with four paws, decoded to bottom-up BGRA.
            assert hashlib.sha256(pixels).hexdigest() == "03681095445526e15ad1071721de692a5ad4849b7d4ea47b1ca9d531a61cf5a0"
    assert hashlib.sha256(pixels).hexdigest() == "aad79a713270ed62a2d5642d80f8b10af5023ee7fcd5200ca94464bddc59c1c1"
    for item in ('data-view="about"', 'id="about"', 'data-pt="Sobre o criador"', 'About the creator',
                 'src="visor.ico"', 'alt="Capybud"', 'href="visor.ico"', 'data-pt="Como contribuir"',
                 'How to contribute', 'GPL-3.0', 'YouTube', 'data-pt="Apoiar no Ko-fi"',
                 'Guia de contribuição', 'Contribution guide', 'pull request', 'saves'):
        assert item in page, item
    # Contribution advice is readable in the launcher, even while the project is private.
    about = page.split('<section id="about"', 1)[1].split('</section>', 1)[0]
    topics = re.findall(r'<details name="contribution">\s*<summary>(.*?)</summary>(.*?)</details>', about, re.S)
    assert len(topics) == 3, "separate paths for reporting, suggesting and coding"
    for (heading, body), (en, pt) in zip(topics, (("Report a problem", "Relatar um problema"),
                                                   ("Suggest a feature", "Sugerir um recurso"),
                                                   ("Submit code", "Enviar código"))):
        assert f'data-pt="{pt}">{en}</span>' in heading and '<svg class="glyph"' in heading
        assert 'data-pt="' in body and "Issues" in body
    assert "pull request" in topics[2][1] and "saves" in about
    links = re.findall(r'<a\s+href="(https://[^"]+)"([^>]*)>', page)
    assert [url for url, _ in links] == [
        "https://github.com/tig3rmast3r/OFXR-Bridge/releases",
        "https://ko-fi.com/petonexus",
        "https://github.com/petonexus",
        "https://www.youtube.com/@petonexusgaming",
        "https://github.com/petonexus/ds2-vr",
        "https://github.com/petonexus/ds2-vr-releases/releases",
        "https://github.com/petonexus/ds2-vr/blob/main/CONTRIBUTING.md",
        "https://github.com/petonexus/ds2-vr/issues",
    ]
    for _, attributes in links:
        assert 'target="_blank"' in attributes and 'rel="noopener noreferrer"' in attributes
    assert not re.search(r'''(?:src|poster)=["']https?://''', page, re.I)


def exercise(server):
    url = urlsplit(server.stdout.readline().decode("ascii").strip())
    assert url.scheme == "http" and url.hostname == "127.0.0.1" and url.port
    key = url.path.strip("/")
    assert re.fullmatch("[0-9a-f]{48}", key)
    host = "http://" + url.netloc

    def request(path, body=None, origin=host, token=key, expect=200, progress=False):
        connection = http.client.HTTPConnection(url.hostname, url.port, timeout=10)
        try:
            headers = {"Origin": origin, "X-DS2VR": token, "Content-Type": "application/json"}
            if progress:
                headers["Accept"] = "application/x-ndjson"
            data = None if body is None else json.dumps(body)
            connection.request("GET" if body is None else "POST", path, data, headers)
            response = connection.getresponse()
            assert response.status == expect, (response.status, expect)
            assert response.getheader("Cache-Control") == "no-store"
            assert "frame-ancestors 'none'" in response.getheader("Content-Security-Policy")
            if progress and expect == 200:
                assert response.getheader("Content-Type") == "application/x-ndjson", "expected live progress"
                return [json.loads(line) for line in response]
            return response.read()
        finally:
            connection.close()

    def action(name, **fields):
        message = json.loads(request(url.path + "action", {"action": name, **fields}))
        assert message["ok"], (name, message.get("error"))
        return message

    page = request(url.path).decode()
    assert f'<meta name="token" content="{key}">' in page and "DS2 VR Player</title>" in page
    branding(page, request(url.path + "visor.ico"))
    pod = page.split('<dialog id="pod-guide"', 1)[1].split("</dialog>", 1)[0]
    assert '<svg class="pod-position"' in pod and "<img " not in pod
    assert 'id="pod-inputs"' in pod and "Belly button" in pod and "Umbigo" in pod
    assert "View hand position" in page and "Ver posição das mãos" in page
    navigation_and_actions(page)
    picture_and_controls(page)
    report_guidance(page)
    for resource in ("light.ttf", "regular.ttf", "medium.ttf"):
        assert len(request(url.path + resource)) > 1000
    request("/", expect=403)
    # Even a body larger than the first read must leave the full local refusal intact.
    for size in (8192, 0):
        body = {"action": "install"}
        if size:
            body["note"] = "x" * size
        assert request(url.path + "action", body, origin="null", expect=403) == b"DS2 VR"
    # Refuse as soon as the headers are known, even if no body follows.
    waiting = http.client.HTTPConnection(url.hostname, url.port, timeout=2)
    try:
        waiting.request("POST", url.path + "action", headers={
            "Origin": "null", "X-DS2VR": key, "Content-Type": "application/json", "Content-Length": "8192"})
        denied = waiting.getresponse()
        assert denied.status == 403 and denied.read() == b"DS2 VR"
    finally:
        waiting.close()
    request(url.path + "action", {"action": "install"}, token="", expect=403)
    before = action("state")
    primary = ctypes.windll.kernel32.GetUserDefaultUILanguage() & 0x3FF
    assert before["language"] == ("pt-BR" if primary == 0x16 else "en")
    assert f'<meta name="language" content="{before["language"]}">' in page
    assert "navigator.language" not in page, "browser locale must not override the Player profile"
    assert before["installed"] == 0 and before["saves"] and before["registered"]
    assert before["previous_build"] == ""
    for hint in ("previous_build", "Previous version", "Versão anterior", "choose Remove, then Install",
                 "clique em Remover e depois em Instalar", "(!installed && !previous) || dirty",
                 "Saves, backups and settings will be kept.", "Seus saves, backups e ajustes serão mantidos."):
        assert hint in page, hint
    assert before.get("metadata_only") is False and before.get("frame_conflict") is False
    assert before.get("mixed_profiles") is True and "mixed_profiles" in page
    assert "12345678901234567" not in json.dumps(before) and "12345678901234568" not in json.dumps(before)
    assert "Some profiles" in page and "Alguns perfis" in page
    assert "Steam Cloud" in page and "nuvem" in page
    assert "frame_conflict" in page and "metadata_only" in page and "external-frames" in page
    assert before["external_ofxr"] == "off" and not before["legacy_ofxr"] and not before["frame_warning"]
    assert before["measure_save"] and not before["measure_simulator"] and before["advice"]["state"] == "none"
    assert not before["launch_timeout"] and not action("busy")["launch_timeout"]
    assert not before["path_recovered"] and 'id="path-recovery"' in page
    assert "saved game folder" in page and "pasta salva do jogo" in page
    target = before["game_revision"]
    assert isinstance(target, str) and target and "params.game_revision=state.game_revision" in page
    for invalid in ({}, {"game_revision": 0}, {"game_revision": "other"}):
        reply = json.loads(request(url.path + "action", {"action": "install", **invalid}))
        assert reply["error"] == "game-changed" and not reply["ok"]
    for hint in ("report-folder", "report-write", "local desktop", "área de trabalho local", "Windows may sync"):
        assert hint in page, hint
    assert (before["frames"], before["picture"], before["own_scale"], before["other_scale"]) == (0, 0, 80, 80)
    assert "hybrid" not in before and "dlssg" not in before
    retired = json.loads(request(url.path + "action", {"action": "ofxr"}))
    assert not retired["ok"] and retired["error"] == "choice"
    assert "VR requires NVIDIA or AMD" in page and "O VR requer NVIDIA ou AMD" in page
    assert before.get("record_unavailable") is False and "record_unavailable" in page
    fields = dict(pt=True, picture=0, quality=2, triple=False, own_scale=80, other_scale=100)
    counter = lambda snapshot: next(item for item in snapshot["fields"] if item["key"] == "fps_overlay")
    visor = lambda snapshot: next(item for item in snapshot["fields"] if item["key"] == "vehicle_visor")
    assert visor(before)["toggle"] and visor(before)["value"] == 1
    assert counter(before)["toggle"] and counter(before)["value"] == 0
    assert 'data-keys="fps_overlay"' in page.split('id="picture"', 1)[1].split('id="comfort"', 1)[0]
    assert before["vr_controller_compatibility"] is True
    assert before["menu_button"] == 0
    identity = list(range(13))
    assert before["control_map"] == before["control_other"] == identity
    assert before["control_profile"] == 0 and before["control_inputs"] == -1
    for mask in [identity[:-1], [True] + identity[1:], [13] + identity[1:], [1] * 13, [0.5] + identity[1:],
                 [7] + identity[1:7] + [0] + identity[8:], None, {}]:
        invalid = dict(action="save", revision=before["revision"], frames=0, control_profile=0, control_map=mask, **fields)
        assert json.loads(request(url.path + "action", invalid))["error"] == "choice"
    for values in [dict(control_profile=2, control_map=identity), dict(control_profile=True, control_map=identity),
                   dict(control_profile=1), dict(control_map=identity), dict(control_profile=0, control_map=identity, control_other=[])]:
        invalid = dict(action="save", revision=before["revision"], frames=0, **values, **fields)
        assert json.loads(request(url.path + "action", invalid))["error"] == "choice"
    assert action("state")["revision"] == before["revision"]
    for choice in (-1, 3, 1.5, "1", True, None):
        invalid = dict(action="save", revision=before["revision"], frames=0, menu_button=choice, **fields)
        assert json.loads(request(url.path + "action", invalid))["error"] == "choice"
    invalid = dict(action="save", revision=before["revision"], frames=0, vr_controller_compatibility="false", **fields)
    assert json.loads(request(url.path + "action", invalid))["error"] == "choice"
    auto = action("save", frames=0, revision=before["revision"], fps_overlay=1, vr_controller_compatibility=False,
                  menu_button=1, vehicle_visor=0, **fields)
    assert auto["vr_controller_compatibility"] is False
    assert auto["menu_button"] == 1
    assert auto["control_map"] == [1, 0] + identity[2:]
    rows = action("controls")["controls"]
    assert any(row["title"] == "L3, toque curto" and row["art"] for row in rows)
    pod_row, = [row for row in rows if row.get("pod")]
    assert pod_row["title"] == "Cápsula no peito" and "umbigo" in pod_row["text"] and len(pod_row["art"]) == 3
    assert visor(auto)["label"] == "Visor completo no veículo" and visor(action("state"))["value"] == 0
    assert counter(auto)["label"] == "Mostrar FPS em VR" and counter(action("state"))["value"] == 1
    off = action("save", frames=1, revision=auto["revision"], **fields)
    assert off["vr_controller_compatibility"] is False, "older clients may omit controller compatibility"
    assert off["menu_button"] == 1, "older clients may omit the menu binding"
    assert counter(off)["value"] == 1, "switching generators keeps the in-game meter"
    assert visor(off)["value"] == 0, "saving another setting keeps the compact compass"
    assert (off["frames"], off["own_scale"], off["other_scale"]) == (1, 80, 100)
    fields.update(own_scale=50, other_scale=75)
    small = action("save", frames=0, preferred_hz=72, revision=off["revision"], fps_overlay=0,
                   vr_controller_compatibility=True, menu_button=2, vehicle_visor=1, **fields)
    assert counter(action("state"))["value"] == 0
    loaded = action("state")
    assert visor(loaded)["value"] == 1
    assert loaded["vr_controller_compatibility"] is True
    assert loaded["menu_button"] == 2
    assert any(row["title"] == "R3, toque curto" and row["art"] for row in action("controls")["controls"])
    assert (loaded["own_scale"], loaded["other_scale"], loaded["preferred_hz"]) == (50, 75, 72)
    assert loaded["hz"] == before["hz"] and loaded["revision"] == small["revision"]
    fields.update(own_scale=90, other_scale=85)
    again = action("save", frames=0, preferred_hz=0, revision=loaded["revision"], smooth_turn_dps=105, turn_degrees=30,
                   menu_button=0, **fields)
    assert again["menu_button"] == 0
    quest = [0, 1, 2, 4, 3, 5, 6, 7, 8, 9, 10, 12, 11]
    index = [13, 1, 2, 5, 4, 3, 6, 8, 7, 10, 9, 11, 12]
    def save_controls(profile, active, inactive):
        state = action("save", frames=0, revision=action("state")["revision"], control_profile=profile, control_map=active,
                       control_other=inactive, **fields)
        assert state["control_profile"] == profile and state["control_map"] == active and state["control_other"] == inactive
        assert state["menu_button"] == 0 and action("state")["control_map"] == active
        return state
    assert "R Grip" in visor(save_controls(1, index, quest))["hint"]
    save_controls(0, quest, index)
    previous = action("save", frames=0, revision=action("state")["revision"], **fields)
    assert previous["control_map"] == quest and previous["control_other"] == index
    again = save_controls(0, identity, identity)
    assert (again["own_scale"], again["other_scale"]) == (90, 85)
    turns = {row["key"]: row["value"] for row in action("state")["fields"]}
    assert (turns["smooth_turn_dps"], turns["turn_degrees"]) == (105, 30)
    again = action("save", frames=0, revision=again["revision"], smooth_turn_dps=0, **fields)
    turns = {row["key"]: row["value"] for row in action("state")["fields"]}
    assert (turns["smooth_turn_dps"], turns["turn_degrees"]) == (0, 30)
    assert again["presets"] == {
        "immersive": dict(scene_way=2, auto_reload=0, magazine_on_b=1, physical_reload=1, immersive_grenades=1, immersive_climbing=1),
        "comfort": dict(scene_way=1, wrist_always=1, watch_buzz=1, tips_when=1, immersive_climbing=0),
    }
    changed = action("preset", revision=again["revision"], preset="immersive", keys=["scene_way", "magazine_on_b"])
    values = {row["key"]: row["value"] for row in changed["fields"]}
    assert {k: v for k, v in values.items() if v != turns[k]} == {"scene_way": 2, "magazine_on_b": 1}
    again = action("preset", revision=changed["revision"], preset="comfort", keys=["scene_way"])
    saved = {row["key"]: row["value"] for row in again["fields"]}
    assert {k: v for k, v in saved.items() if v != values[k]} == {"scene_way": 1}
    assert (again["own_scale"], again["other_scale"], again["language"]) == (90, 85, "pt-BR")
    assert '<meta name="language" content="pt-BR">' in request(url.path).decode()

    def tracked(name, **params):
        *steps, result = request(url.path + "action", {"action": name, "game_revision": target, **params}, progress=True)
        assert all(set(step) == {"stage", "done", "total"} for step in steps), "only aggregate progress, no filenames"
        return steps, result

    request(url.path + "action", {"action": "install"}, origin="null", expect=403, progress=True)
    game = Path(before["game"])
    assert game.parent.name.startswith(f"stand-in-{server.pid}-") and (game / "stand-in.exe").read_bytes() == b"abc"
    copies = game.parent / "Profile" / "backups"
    assert not copies.exists()
    # A save from the current Player must not erase either of the separate Alpha 2.6 layouts.
    profile_path = copies.parent / "fit.json"
    original = profile_path.read_bytes()
    touch = [0, 1, 2, 4, 3, 5, 6, 7, 8, 9, 10, 12, 11]
    index = [13, 1, 2, 5, 4, 3, 6, 8, 7, 10, 9, 11, 12]
    for profile, active, other in ((0, touch, index), (1, index, touch)):
        layouts = dict(control_profile=profile, control_map=active, control_other=other)
        profile_path.write_text(json.dumps(dict(json.loads(original), **layouts)), encoding="utf-8")
        loaded = action("state")
        assert layouts.items() <= loaded.items()
        kept = action("save", revision=loaded["revision"], frames=0, **fields)
        assert layouts.items() <= json.loads(profile_path.read_bytes()).items()
        # A legacy Menu-only edit swaps the active shortcut and leaves the second profile alone.
        action("save", revision=kept["revision"], menu_button=2, frames=0, **fields)
        saved = json.loads(profile_path.read_bytes())
        layouts["control_map"] = [2, 1, active[0], *active[3:]]
        assert saved["menu_button"] == 2 and layouts.items() <= saved.items()
    profile_path.write_bytes(original)
    again = action("state")
    # A blocked backup location stops the operation before any DLL is installed. Retry on the same page.
    copies.touch(exist_ok=False)
    try:
        steps, failed = tracked("install")
        assert steps[0]["stage"] == "check" and steps[-1]["stage"] == "copy"
        assert not failed["ok"] and failed["error"] == "write" and action("state")["installed"] == 0
    finally:
        copies.unlink()
    steps, installed = tracked("install")
    assert installed["ok"] and installed["installed"] == 1 and installed["backed_up"] is True
    assert list(dict.fromkeys(s["stage"] for s in steps)) == ["check", "read", "copy", "verify", "install", "confirm"]
    for stage in ("copy", "verify"):
        assert [(s["done"], s["total"]) for s in steps if s["stage"] == stage] == [(0, 2), (1, 2), (2, 2)]
    assert tracked("install")[1]["error"] == "occupied"
    backup, = copies.iterdir()
    assert backup.suffix != ".partial" and (backup / "12345678901234567/manualsave1.dat").read_bytes() == b"one"
    assert (backup / "12345678901234568/game_settings.cfg").read_bytes() == b"settings only"
    for hint in ('id="progress"', 'id="blocker"', 'id="recheck"', 'application/x-ndjson', 'Verifying backup',
                 'Conferindo a cópia', 'Save settings before installing', 'Salve os ajustes antes de instalar'):
        assert hint in page, hint
    assert action("remove", confirm=True, game_revision=target)["installed"] == 0
    assert action("record", on=True, always=True)["always"] is True
    assert action("record", on=False)["record"] is False
    assert action("install", game_revision=target)["installed"] == 1
    owner, previous = "a" * 32, "b" * 32
    manual = action("save", frames=1, revision=again["revision"], **fields)
    def refused_measure(revision, why):
        response = json.loads(request(url.path + "action", {
            "action": "measure", "page": owner, "revision": revision, "game_revision": target}))
        assert not response["ok"] and response["error"] == why, "measurement cannot start with incompatible or outdated settings"
        assert not action("busy")["opening"]

    refused_measure(manual["revision"], "measure-mode")
    assert action("state")["revision"] == manual["revision"]
    again = action("save", frames=0, revision=manual["revision"], **{**fields, "picture": 2})
    refused_measure(manual["revision"], "changedfit")
    for name in ("play", "prepare", "measure"):
        unseen = {"action": name, "mixed_profiles_hidden": True, "page": owner, "revision": again["revision"], "game_revision": target}
        reply = json.loads(request(url.path + "action", unseen))
        assert not reply["ok"] and reply["error"] == "mixed-profiles", "show the new warning before any Steam launch"
        assert not action("busy")["opening"]
    assert "params.mixed_profiles_hidden=$('mixed-profiles').hidden" in page
    assert "error.message==='mixed-profiles'" in page and "$('mixed-profiles').hidden=false" in page
    steps, started = tracked("measure", page=owner, revision=again["revision"])
    assert started["ok"] and started["opening"] is True and started["backed_up"] is True
    assert not started["game_detected"] and not started["launch_ended"] and not action("busy")["game_detected"]
    assert list(dict.fromkeys(s["stage"] for s in steps)) == ["check", "read", "copy", "verify", "launch"]
    assert tracked("play")[1]["error"] == "opening" and len(list(copies.iterdir())) == 3
    for command in ("measure-cancel", "measure-pulse"):
        external = {"action": command, "page": owner}
        request(url.path + "action", external, origin="null", expect=403)
        request(url.path + "action", external, token="", expect=403)
        for fields in ({}, {"page": ""}, {"page": previous}):
            stale = json.loads(request(url.path + "action", {"action": command, **fields}))
            assert not stale["ok"], "another page or a late message cannot change the active measurement"
    assert action("measure-pulse", page=owner)["ok"]
    assert action("busy")["measure"]["phase"] == "queued"
    assert action("state")["revision"] == again["revision"]
    stopped = action("measure-cancel", page=owner)
    assert stopped["measure"]["phase"] == "stopped" and stopped["measure"]["why"] == "cancelled"
    assert stopped["opening"] and stopped["revision"] == again["revision"]
    assert tracked("play")[1]["error"] == "opening", "cancelling measurement must not allow a duplicate launch"
    assert action("busy")["measure"]["phase"] != "queued"
    assert not json.loads(request(url.path + "action", {"action": "measure-pulse", "page": owner}))["ok"]
    assert action("state")["revision"] == again["revision"]
    assert "pagehide" in page and "keepalive" in page and "measure-pulse" in page


def verify_package(program, library, environment):
    """The distributed program can compare its files even when launched from somewhere else."""
    from shutil import copyfile
    from tempfile import TemporaryDirectory

    option = "--verify-package"
    if option.encode("utf-16-le") not in program.read_bytes():
        raise AssertionError("missing offline package check")
    with TemporaryDirectory(prefix="DS2 VR ") as work:
        root = Path(work) / "Versão"
        root.mkdir()
        exe = root / "DS2 VR Player.exe"
        copyfile(program, exe)
        manual = root / "Manual" / "version.dll"
        manual.parent.mkdir()

        def check(valid):
            result = subprocess.run([exe, option], env=environment, cwd=work, timeout=10)
            assert result.returncode == (0 if valid else 13), (result.returncode, valid)

        check(False)
        copyfile(library, manual)
        check(True)
        with manual.open("r+b") as file:
            file.seek(-1, 2)
            last = file.read(1)
            file.seek(-1, 2)
            file.write(bytes([last[0] ^ 1]))
        check(False)
        assert sorted(p.name for p in root.iterdir()) == [exe.name, "Manual"]


if __name__ == "__main__":
    environment = dict(os.environ)
    assert all(not (Path(folder) / name).exists() for folder in os.get_exec_path(environment) for name in ("python.exe", "python3.exe", "py.exe"))
    verify_package(Path(sys.argv[2]), Path(sys.argv[3]), environment)
    with subprocess.Popen([sys.argv[1], "--serve"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, env=environment) as server:
        try:
            exercise(server)
        finally:
            server.stdin.close()
            server.wait(timeout=12)
        assert server.returncode == 0
