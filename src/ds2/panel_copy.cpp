#include "ds2/panel_copy.h"

#include <algorithm>

#include "core/control_art.h"
#include "core/control_pictures.h"
#include "core/ladder_aim.h"

namespace ds2 {
namespace {

struct ControlTranslation {
    std::string_view key;
    core::ControlRow text;
};

constexpr ControlTranslation kPortuguese[] = {
    {"On foot", {"A pé", "A pé", "Nenhuma ação."}},
    {"Left stick", {"Analógico esquerdo", "Anda na direção do olhar. Clique para correr ou balance os dois braços.", "Menu principal, listas e mapa. Para o D-pad, solte e leve à orelha esquerda."}},
    {"Right stick", {"Analógico direito", "Gire para os lados. Clique para pular. Empurre para baixo ou abaixe a cabeça para agachar.", "Equivale ao analógico direito do controle."}},
    {"Right A", {"A da direita", "Pegue, colete ou entregue um item.", "A"}},
    {"Crystals", {"Cristais", "Ao ver a opção de coletar, estenda a mão aberta para baixo e para o lado. Pare um instante. Repita o gesto ou caminhe com a mão estendida.", "Nenhuma ação."}},
    {"Left X", {"X da esquerda", "Converse, interaja, suba em um veículo ou descanse. Siga o aviso na tela para tocar ou segurar.", "X"}},
    {"Door, vehicle or terminal", {"Porta, veículo ou terminal", "Quando aparecer o X, estenda uma mão e feche devagar. Mantenha a outra aberta.", "Nenhuma ação."}},
    {"Like a structure or cargo", {"Curtir estrutura ou carga", "Perto de uma construção ou carga de outro jogador, segure o Grip, tire o polegar dos botões e faça um joinha. Um ícone confirma a curtida.", "Nenhuma ação."}},
    {"Left ear", {"Orelha esquerda", "Erga a mão esquerda e segure Grip para ver a bússola. Com as mãos vazias, marque com o gatilho direito. Ande com o analógico esquerdo.", "O analógico vira o D-pad. No mapa, mova para a esquerda para abrir a roda."}},
    {"Right ear", {"Orelha direita", "Leve a mão direita à orelha para escanear o terreno. Mantenha a mão ali para usar o analógico como direcional. O esquerdo ainda controla a caminhada.", "O analógico direito vira o D-pad. Não precisa apertar o Grip."}},
    {"Left wrist", {"Pulso esquerdo", "Solte os dois Grips e os gatilhos. Olhe o pulso esquerdo. Do centro, mova o analógico direito para cima (Armas), para baixo (Ferramentas) ou à direita (Ações).", "No mapa, olhe o pulso e mova o analógico esquerdo à esquerda para a roda."}},
    {"Wheel of items", {"Roda de itens", "Solte o analógico direito. Aponte com a mão direita ou mova o analógico. Confirme com Grip direito ou Y. A muda de aba. X vira a página ou pega a ferramenta na caixa.", "Nenhuma ação."}},
    {"Jump with the body", {"Pular com o corpo", "Erga os braços acima da cabeça, mesmo correndo ou com uma arma sem mirar. Ao aterrissar, a câmera mantém a altura e só as mãos aparecem.", "Nenhuma ação."}},
    {"Ladder or anchor", {"Escada ou âncora", "Mire com o gatilho esquerdo e coloque com o direito. Golpe para baixo vale para âncoras e escadas no Imersivo. Modos em Ajustes → Experimental.", "Nenhuma ação."}},
    {"Length of a ladder", {"Tamanho da escada", "Na prévia, X muda o tamanho quando disponível. No modo Imersivo, afaste as mãos fechadas para alongar ou junte para encurtar.", "Nenhuma ação."}},
    {"Ladder in both hands", {"Escada com as duas mãos", "No modo Imersivo, segure os dois Grips para ver a prévia. Alinhe uma mão à frente da outra para mirar. Solte os dois Grips para colocar.", "Nenhuma ação."}},
    {"Left hand on a ladder", {"Mão esquerda na escada", "No modo Imersivo, segure a escada com a esquerda para ver a prévia. Mire com a direita e solte o Grip esquerdo para colocar.", "Nenhuma ação."}},
    {"Backpack", {"Mochila", "Segure as alças e mantenha os braços afastados para tirar a mochila. Você também pode segurar Y para tirar ou colocar a mochila.", "Nenhuma ação."}},
    {"Pod on the chest", {"Cápsula no peito", "Leve as mãos abertas à base, na altura do umbigo. Aperte os dois Grips e fique parado por 1 s. Quando a cápsula acompanhar as mãos, embale devagar. Solte os dois para devolvê-la.", "Nenhuma ação."}},
    {"Hold the breath", {"Prender a respiração", "Feche uma mão vazia diante da boca. Abra a mão para voltar a respirar.", "Nenhuma ação."}},
    {"Look far", {"Ver longe", "Na roda, selecione a opção em Ações e olhe em volta. O gatilho direito marca o centro da visão. Qualquer outro botão fecha.", "Nenhuma ação."}},
    {"Watch buzzes", {"Relógio vibra", "Uma vibração leve na mão esquerda indica mensagem ou chamada. Três vibrações fortes indicam perigo. Desative os alertas no painel se preferir.", "Nenhuma ação."}},
    {"Photo", {"Foto", "Na roda, escolha Foto em Ações. Durante a contagem regressiva, abaixe o braço e enquadre a foto com o olhar. Veja a foto no pulso esquerdo.", "Nenhuma ação."}},
    {"Drink from the canteen", {"Beber do cantil", "Segure o Grip esquerdo e leve a mão à boca duas vezes. A primeira vez gera uma vibração. Ou selecione o cantil em Ferramentas e leve uma das mãos à boca.", "Nenhuma ação."}},
    {"Gun", {"Arma", "Arma", "Nenhuma ação."}},
    {"Left Y", {"Y da esquerda", "Toque para sacar ou guardar a arma. Segure o Grip esquerdo e toque em Y para trocar de arma.", "Y"}},
    {"Triggers", {"Gatilhos", "Segure o gatilho esquerdo ou o Grip direito para mirar. No rifle de precisão, isso abre a luneta. Aperte o gatilho direito para atirar.", "Equivalem aos gatilhos do controle de Xbox."}},
    {"Reload", {"Recarga", "Aperte B para ejetar antes de esvaziar. Segure o Grip esquerdo no quadril, leve o carregador à arma e solte. No fuzil, puxe o ferrolho. A pistola já está pronta.", "Nenhuma ação."}},
    {"Left hand on the gun", {"Mão esquerda na arma", "Segure a parte da frente da arma com a mão esquerda para firmar a mira e ajustar a altura do cano.", "Nenhuma ação."}},
    {"Spray", {"Spray", "Segure o Grip direito e aperte o gatilho direito. Mire no tronco, nas costas ou na caixa na outra mão para reparar a embalagem. Para outros usos, mire à frente.", "Nenhuma ação."}},
    {"Gun away", {"Guardar a arma", "Leve a mão direita ao quadril e aperte o Grip direito uma vez.", "Nenhuma ação."}},
    {"Grenade", {"Granada", "Segure o Grip direito para mirar e aperte o gatilho direito para lançar. Com Granadas imersivas, segure o Grip direito e solte durante o arremesso.", "Nenhuma ação."}},
    {"Fight", {"Luta", "Luta", "Nenhuma ação."}},
    {"Punch", {"Soco", "Aperte o Grip e o gatilho juntos e soque para a frente. O golpe acerta onde o punho encosta.", "Nenhuma ação."}},
    {"Blow with a crate", {"Golpe com uma caixa", "Golpeie o inimigo à frente com um movimento rápido da caixa. Ela sai da mão no impacto.", "Nenhuma ação."}},
    {"Guard", {"Defesa", "Mantenha os dois punhos fechados e juntos diante da boca ou do rosto.", "Nenhuma ação."}},
    {"Dodge", {"Esquiva", "Em posição de defesa, mova a cabeça rapidamente para um dos lados.", "Nenhuma ação."}},
    {"Losing your balance", {"Equilíbrio", "Ao andar ou correr, abra os braços sem apertar nada ou segure as duas alças no peito. Se uma mão vibrar mais, pegue a alça oposta. Ajuste em Braços e equilíbrio.", "Nenhuma ação."}},
    {"Break free", {"Se soltar", "Se algo agarrar você, sacuda as mãos de um lado para o outro ou aperte B várias vezes.", "Nenhuma ação."}},
    {"Right B", {"B da direita", "Cancela a ação. Para atacar com B, ative Soco no B também.", "B"}},
    {"Cargo", {"Carga", "Carga", "Nenhuma ação."}},
    {"One grip", {"Uma pegada", "Segure pela alça ou borda. Solte para largar, atrás do ombro para guardar, no braço oposto para deixar a carga ou durante um movimento rápido para arremessar.", "Botão de ombro do mesmo lado. No mapa, segure e arraste com a mão."}},
    {"Both grips", {"As duas pegadas", "Carregue volumes grandes com as duas mãos. Solte uma para manter a carga na outra. Cada mão vibra uma vez ao pegar uma alça da mochila.", "Botões de ombro. No mapa, afaste ou junte as mãos para dar zoom."}},
    {"Catch a piece", {"Pegar no ar", "Feche uma mão vazia sobre a carga enquanto ela estiver no ar.", "Nenhuma ação."}},
    {"Cargo list", {"Lista da carga", "Leve a mão direita vazia e aberta atrás da cintura, dedos para trás. Pare. Escolha com o analógico direito e pegue com o Grip direito. Volte a mão para fechar.", "Nenhuma ação."}},
    {"Arrange the load", {"Arrumar a carga", "Com a lista aberta, empurre a base da mochila para cima com a mão aberta ou escolha a última opção. A lista avisa se a carga já estava organizada.", "Nenhuma ação."}},
    {"Gun from the cargo", {"Arma da carga", "Segure a arma embalada na mão direita e bata nela com a mão esquerda aberta para equipar. Pressione Y para guardar.", "Nenhuma ação."}},
    {"Box in the hand", {"Caixa na mão", "Segure a caixa perto do rosto, sem mexer, e olhe para ela para ver peso, estado e cuidados.", "Nenhuma ação."}},
    {"Vehicle", {"Veículo", "Veículo", "Nenhuma ação."}},
    {"Vehicle visor", {"Visor no veículo", "Segure o Grip esquerdo junto à orelha esquerda para ver distâncias e marcações. Olhe para um ponto e toque em X quando puder marcar. Para ver o resumo, desative o visor completo em Conforto.", "Nenhuma ação."}},
    {"Pedals", {"Pedais", "O gatilho direito acelera. O esquerdo freia e dá ré.", "Nenhuma ação."}},
    {"Motorcycle handlebar", {"Guidão da moto", "Segure o guidão com uma ou as duas mãos e vire para dirigir. Também dá para usar o analógico esquerdo.", "Nenhuma ação."}},
    {"Coffin board", {"Prancha", "Vire com o analógico esquerdo ou incline-se (Experimental). Agache ao acelerar para o turbo. Para pular, agache e suba erguendo os braços ou clique no analógico direito.", "Nenhuma ação."}},
    {"Cargo on the board", {"Carga na prancha", "Quando houver carga disponível, reduza a velocidade. Baixe a mão aberta do controle que vibra. Aperte o Grip desse lado ou A.", "Nenhuma ação."}},
    {"Truck lever", {"Alavanca do caminhão", "Com a mão direita, segure a alavanca à frente da coxa. Mova para os lados para dirigir ou use o analógico esquerdo.", "Nenhuma ação."}},
    {"Take a vehicle apart", {"Desmontar um veículo", "Fique ao lado do veículo e mantenha os dois analógicos pressionados.", "Nenhuma ação."}},
    {"Climbing", {"Escalada", "Escalada", "Nenhuma ação."}},
    {"Edge of a rock or a wall", {"Quina de pedra ou muro", "Segure a borda e puxe para baixo. A arma é guardada automaticamente. Ative Duas mãos nas bordas para exigir as duas mãos.", "Nenhuma ação."}},
    {"Top of a ladder, rock ahead", {"Topo da escada, com pedra na frente", "Olhe para a pedra, segure o último degrau com as duas mãos e puxe para baixo para pular na pedra.", "Nenhuma ação."}},
    {"Climbing rope", {"Corda de escalada", "Para subir, segure mais alto e puxe para baixo. Para descer, segure mais baixo e empurre para cima. Com a opção Cordas e escadas com as mãos ligada, o analógico esquerdo só desce a corda.", "Nenhuma ação."}},
    {"Menus", {"Menus", "Menus", "Nenhuma ação."}},
    {"Menu button, short press", {"Botão Menu, toque curto", "Abre e fecha este painel. Nos pontos de interação do quarto privado, abre o terminal. Durante as cenas, abre o menu do jogo.", "Fecha o menu do jogo (Start)."}},
    {"Menu button, held about 1 s", {"Botão Menu, segure por cerca de 1 s", "Abre o menu do jogo (Start). Nos pontos de interação do quarto privado, abre este painel.", "Abre este painel."}},
    {"Finger on the left wrist", {"Dedo no pulso esquerdo", "Olhe o pulso esquerdo e toque nele com um dedo da mão direita aberta. A pé ou em um veículo, abre o menu do jogo. No quarto privado, abre o terminal.", "Cada toque equivale a um toque em View."}},
};

}  // namespace

FitCopy FitWords(core::FitKey key, core::UiLanguage language) {
    using enum core::FitKey;
    if (language == core::UiLanguage::Portuguese) {
        switch (key) {
        case CameraHeight: return {"Altura da câmera", "Ajuste a altura dos olhos a pé"};
        case BoardHeight: return {"Altura na prancha", "Altura dos olhos na prancha"};
        case TurnDegrees: return {"Ângulo do giro", "Ângulo de cada passo com o giro contínuo desligado"};
        case CrouchDepth: return {"Altura de agachamento", "Quanto abaixar a cabeça para agachar"};
        case Vibration: return {"Vibração", "Intensidade da vibração dos controles"};
        case SubtitleDistance: return {"Distância das legendas", ""};
        case SubtitleBelow: return {"Ângulo das legendas abaixo dos olhos", ""};
        case OwnRenderScale:
        case RenderScale: return {"Escala de renderização", "Resolução por olho antes da ampliação."};
        case SmoothTurn: return {"Giro contínuo", "Velocidade com o analógico no limite. Use zero para girar em passos."};
        case TruckSeat: return {"Banco do caminhão", "Altura dos olhos no caminhão"};
        case MotorcycleSeat: return {"Banco da moto", "Altura dos olhos na moto"};
        case AutoReload: return {"Recarga automática", "Na recarga manual, pegue o carregador no quadril e encaixe. No fuzil, puxe o ferrolho."};
        case PhysicalReload: return {"Inserção física do carregador", "Para recarregar manualmente, empurre o carregador para cima, em linha reta, até encaixar. Depois, solte-o. Desative esta opção para usar a inserção assistida."};
        case ImmersiveGrenades: return {"Granadas imersivas", "Grip mira e gatilho lança. Ative para soltar o Grip durante o arremesso."};
        case ThrowStrength: return {"Força do arremesso", "Em 100%, a granada sai na velocidade da mão no modo imersivo."};
        case WristAlways: return {"Pulso sempre visível", "Desative para ver o painel do pulso só quando olhar para ele."};
        case GlovesOnly: return {"Só luvas", "A pé e na prancha, o corpo fica oculto e as mãos continuam visíveis."};
        case PunchOnB: return {"Soco no B também", "Desative para dar socos só com o movimento das mãos."};
        case MagazineOnB: return {"Ejetar só com B", "Desative para soltar o carregador vazio automaticamente."};
        case ClimbWithBoth: return {"Duas mãos nas bordas", "Segure a borda com as duas mãos e puxe para baixo. Desative para usar só uma."};
        case ImmersiveClimbing: return {"Cordas e escadas com as mãos", "Desative para subir com o analógico. Com a opção ligada, ele ainda desce cordas e sai no topo da escada."};
        case LeanLight: return {"Mostrar o lado que puxa", "Ao perder o equilíbrio, uma luz indica para que lado a carga puxa."};
        case SoonerHands: return {"Mãos adiantadas", "Experimental. Reduz o atraso da mão livre, mas pode deixar o movimento menos fluido."};
        case WatchBuzz: return {"Relógio vibra", "O controle esquerdo vibra ao receber mensagens, chamadas ou alertas de perigo"};
        case RoomEyes: return {"Quarto em primeira pessoa", "Desative para ver o quarto privado em tela plana."};
        case GameNotices: return {"Avisos no canto", "Escolha quais avisos do jogo aparecem no canto superior esquerdo."};
        case SceneWay: return {"Cenas", "Veja as cenas numa janela com profundidade ou ao seu redor."};
        case TipsWhen: return {"Tutorial", "Até aprender oculta a dica após 3 acertos. Ela volta após 14 dias sem usar o gesto."};
        case Tips: return {"Tamanho das dicas", "As dicas aparecem no canto inferior esquerdo."};
        case TipsSeen: return {"Reiniciar tutorial", "Mostre todas as dicas até aprender cada gesto de novo."};
        case ShouldersLower: return {"Ombros mais baixos", "Abaixe os ombros em relação à cabeça."};
        case BreathPace: return {"Velocidade agachado sem respirar", "Aumento da velocidade ao andar agachado com a respiração presa"};
        case RunPace: return {"Correr com os braços", "Aumento da velocidade ao correr balançando os braços"};
        case FpsOverlay: return {"Mostrar FPS em VR", "Pico é o maior intervalo entre pares novos. Enviados inclui gerados e repetidos. Veja a saída do OFXR com F6."};
        case LadderPlacement: return {"Posicionar escada", "Mire com as mãos, com a mira estabilizada do controle direito ou com o centro da visão."};
        case AimWeight: return {"Inércia leve na mira", "Suaviza movimentos pequenos ao mirar com armas longas. Giros amplos continuam diretos."};
        case BoardLean: return {"Inclinação na prancha", "Incline a cabeça e o tronco juntos para virar. O analógico esquerdo tem prioridade."};
        case VehicleVisor: return {"Visor completo no veículo", "Segure o Grip esquerdo junto à orelha esquerda para ver a bússola e as distâncias. Desative para ver o resumo."};
        default: break;
        }
    }
    const auto& range = core::RangeOf(key);
    return {range.label, range.hint};
}

void LadderWords(const core::Fit& fit, std::string& value, std::string& hint) {
    const auto tr = [&](const char* en, const char* pt) { return core::UiText(fit.language(), en, pt); };
    switch (static_cast<core::LadderPlacement>(fit.Get(core::FitKey::LadderPlacement))) {
    case core::LadderPlacement::Immersive:
        value = tr("Immersive", "Imersivo");
        hint = tr("Default. Aim with one or both hands. Place with a gesture or the right trigger.",
                  "Padrão. Mire com uma ou duas mãos. Coloque com um gesto ou com o gatilho direito.");
        break;
    case core::LadderPlacement::Stabilized:
        value = tr("Stabilized", "Estabilizado");
        hint = tr("Wrist roll won't tilt the ladder. Hold the left trigger to aim and pull the right to place.",
                  "Girar o pulso não inclina a escada. Segure o gatilho esquerdo e confirme com o direito.");
        break;
    case core::LadderPlacement::Head:
        value = tr("Head aiming", "Com a cabeça");
        hint = tr("Look at the base. Hold the left trigger to lock the slope. Pull the right to place.",
                  "Olhe para a base. Segure o gatilho esquerdo para fixar o ângulo. Confirme com o direito.");
        break;
    }
}

void SettingControls(const core::Fit& fit, core::FitKey key, std::string& label, std::string& hint) {
    const auto map = fit.Controls();
    if (map.Simple()) return;
    using enum core::ControlSlot;
    const bool pt = fit.language() == core::UiLanguage::Portuguese;
    const auto cap = [&](core::ControlSlot slot) { return std::string(core::ControlLabel(map, slot, fit.language(), true)); };
    if (key == core::FitKey::PunchOnB) {
        label = pt ? "Soco com " + cap(Back) : "Punch with " + cap(Back);
        hint = pt ? "Desative para dar socos só com o movimento das mãos." : "When off, punch only with your hands.";
    } else if (key == core::FitKey::MagazineOnB) {
        label = pt ? "Ejetar só com " + cap(Back) : "Eject only with " + cap(Back);
    } else if (key == core::FitKey::VehicleVisor) {
        hint = pt ? "Segure " + cap(GripLeft) + " junto à orelha esquerda para ver a bússola e as distâncias. Desative para ver o resumo." :
                    "Hold " + cap(GripLeft) + " by your left ear for the compass and distances. Turn off for a compact view.";
    } else if (key == core::FitKey::BoardLean) {
        hint = pt ? "Incline a cabeça e o tronco juntos para virar. " + cap(Move) + " tem prioridade." :
                    "Lean your head and torso together to turn. " + cap(Move) + " takes priority.";
    } else if (key == core::FitKey::ImmersiveGrenades) {
        hint = pt ? "Mire com " + cap(GripRight) + ". Solte durante o arremesso. Se desligado, lance com " + cap(Fire) + "." :
                    "Aim with " + cap(GripRight) + ". Release during the swing. When off, throw with " + cap(Fire) + ".";
    } else if (key == core::FitKey::LadderPlacement) {
        const auto mode = static_cast<core::LadderPlacement>(fit.Get(key));
        if (mode == core::LadderPlacement::Immersive)
            hint = pt ? "Mire com as mãos. Coloque com um gesto ou com " + cap(Fire) + "." :
                        "Aim with your hands. Place with a gesture or " + cap(Fire) + ".";
        else {
            const bool head = mode == core::LadderPlacement::Head;
            hint = pt ? "Segure " + cap(Aim) + (head ? ", mire com a cabeça" : ", use a mira estabilizada") + " e confirme com " + cap(Fire) + "." :
                        "Hold " + cap(Aim) + (head ? ", aim with your head" : ", use steady aim") + " and place with " + cap(Fire) + ".";
        }
    }
}

std::string RenderSize(const PictureNow& now, core::UiLanguage language) {
    const auto tr = [language](const char* en, const char* pt) { return std::string(core::UiText(language, en, pt)); };
    const auto [left, right, height] = now.measured_px;
    if (left && right && height) {
        const auto width = left == right ? std::to_string(left) :
            tr("L ", "E ") + std::to_string(left) + tr(" / R ", " / D ") + std::to_string(right);
        return tr("Measured ", "Medição ") + width + " x " + std::to_string(height);
    }
    const auto [width, high] = now.measured_single;
    if (!left && !right && !height && width && high)
        return tr("Measured · 1 view ", "Medição · 1 vista ") + std::to_string(width) + " x " + std::to_string(high);
    if (!now.drawn_px[0] || !now.drawn_px[1]) return {};
    return tr("Estimate ", "Estimativa ") + std::to_string(now.drawn_px[0]) + " x " + std::to_string(now.drawn_px[1]);
}

FitCopy FormWords(PictureForm form, core::UiLanguage language) {
    const bool portuguese = language == core::UiLanguage::Portuguese;
    switch (form) {
    case PictureForm::Today: break;  // a trial's
    case PictureForm::Sharp:
        return portuguese ? FitCopy{"Balanced", "Dois olhos com o centro mais nítido."}
                          : FitCopy{"Balanced", "Both eyes with a sharper center."};
    case PictureForm::Whole:
        return portuguese ? FitCopy{"Quality", "Dois olhos mais nítidos por inteiro. Requer mais memória de vídeo."}
                          : FitCopy{"Quality", "Both eyes sharper across the image. Uses more video memory."};
    case PictureForm::OneEye:
        return portuguese ? FitCopy{"Performance", "One Eye experimental. Confira mãos, folhas e bordas em movimento."}
                          : FitCopy{"Performance", "Experimental One Eye. Check hands, leaves and edges in motion."};
    }
    return {};
}

FitCopy IdeaWords(core::Idea idea, core::UiLanguage language) {
    using enum core::Idea;
    const auto say = [language](FitCopy english, FitCopy portuguese) { return language == core::UiLanguage::Portuguese ? portuguese : english; };
    switch (idea) {
    case Ladder: return say({"Ladder by hand", "Both grips show it, lengthen it and lay it"}, {"Escada com as mãos", "Os dois Grips mostram, aumentam e colocam"});
    case Items: return say({"More in the wheel", "The spray and your companion, when you carry them, under Tools"}, {"Mais itens na roda", "O spray e o boneco, quando estão com você, em Ferramentas"});
    case WalkOneEye: return say({"One eye while walking", "Lighter. A sleeve may tear for a moment. Quick hands get both"}, {"Um olho ao andar", "Mais leve. A manga pode rasgar por um instante. Mão rápida usa os dois"});
    default: break;  // no row
    }
    return {};
}

std::vector<core::ControlRow> GuideWords(core::UiLanguage language, core::MenuButton binding) {
    const bool left = binding == core::MenuButton::LeftStick, right = binding == core::MenuButton::RightStick;
    if (language == core::UiLanguage::Portuguese) return {
        {"Antes de começar", "", ""},
        {"Centralizar", "Na posição de jogo, olhe em frente. Use o gatilho direito em Ajustes e depois em Centralizar. Aguarde Centralizado e feche com B.", ""},
        {"Menu principal", "Com a mão baixa, mova o analógico esquerdo para cima ou para baixo. Confirme com A no controle direito.", "Para o D-pad, solte o analógico e use junto à orelha, sem apertar o Grip."},
        {"Sem resposta?", "Se o menu não responder após fechar o Guia, confira se Compatibilidade dos controles VR está ativa em Início no Player. Se mudar, salve e reabra o jogo.", ""},
        {"Altura", "Para ajustar a vista a pé, abra Ajustes, Conforto e Altura da câmera.", ""},
        {"Este painel", left ? "A pé, clique no analógico esquerdo (L3). Segure para abrir o menu do jogo. Nas cenas, o jogo recebe o botão." :
                        right ? "A pé, clique no analógico direito (R3). Segure para abrir o menu do jogo. Nas cenas, o jogo recebe o botão." :
                                "A pé, toque em Menu no controle esquerdo. Segure para abrir o menu do jogo. Nas cenas, o jogo recebe o botão.",
                        "Nos menus ou ao interagir no quarto, segure o mesmo botão por 1 s para abrir o painel."},
        {"Itens e armas", "", ""},
        {"Abrir a roda", "A pé, solte os dois Grips e os gatilhos. Olhe para o pulso esquerdo como se fosse ver as horas.", ""},
        {"Roda de itens", "Do centro, mova o analógico direito para cima (Armas), para baixo (Ferramentas) ou à direita (Ações). Deixe o analógico voltar ao centro.", ""},
        {"Escolher um item", "Aponte com a mão direita ou mova o analógico direito até o item. Confirme com o Grip direito ou Y. Para mudar de aba, solte o analógico e toque em A.", ""},
        {"Trocar de arma", "Fora da roda, segure o Grip esquerdo e toque em Y para passar à próxima arma. Toque só em Y para sacar ou guardar.", ""},
        {"Cinco gestos", "", ""},
        {"Orelha direita", "Encoste nela para acionar o sensor e ver o terreno.", ""},
        {"Pulso esquerdo", "Olhe para o pulso para ver a vida, o objetivo e a carga.", ""},
        {"Pegar carga", "Encoste na carga e segure o Grip. Com a caixa em uma mão, pare atrás do ombro. Uma vibração indica espaço. Solte ali para guardar.", ""},
        {"Alças da mochila", "Ao andar ou correr, abra os braços sem apertar nada ou segure as alças no peito. Em Ajustes, Conforto, use Medir para adaptar o gesto.", ""},
        {"Porta, veículo ou terminal", "Quando aparecer o X, estenda uma mão e feche devagar. Mantenha a outra aberta.", ""},
        {"Mais gestos", "Abra Controles para consultar todos os gestos. Volte a este guia quando quiser.", ""}};
    return {
        {"Before you start", "", ""},
        {"Recenter", "Sit or stand as you will play. Look ahead. Use the right trigger on Settings, then Recenter. Wait for Recentered and press B to close.", ""},
        {"Main menu", "Keep your left hand down. Move the left stick up or down and press A on the right controller to confirm.", "For the D-pad, center the stick and use it by your ear without pressing Grip."},
        {"No response?", "If the menu won't respond after you close the Guide, check that VR Controller Compatibility is on in Player Home. If you change it, save and restart the game.", ""},
        {"Height", "To adjust your view on foot, open Settings, Comfort, then Camera height.", ""},
        {"This panel", left ? "On foot, click the left stick (L3). Hold it for the game's menu. During cutscenes, the game handles the button." :
                       right ? "On foot, click the right stick (R3). Hold it for the game's menu. During cutscenes, the game handles the button." :
                               "On foot, tap Menu on the left controller. Hold it for the game's menu. During cutscenes, the game handles the button.",
                       "In menus or when interacting in your room, hold the same button for 1 s to open this panel."},
        {"Items and weapons", "", ""},
        {"Open the wheel", "On foot, release both Grips and triggers. Look at your left wrist as if checking a watch.", ""},
        {"Item wheel", "From center, tilt the right stick up for Weapons, down for Tools or right for Actions. Let the stick return to center.", ""},
        {"Choose an item", "Point with your right hand or tilt the right stick toward an item. Press right Grip or Y to select. To change tabs, center the stick and tap A.", ""},
        {"Switch weapons", "With the wheel closed, hold left Grip and tap Y for the next weapon. Tap Y alone to draw or holster.", ""},
        {"Five gestures", "", ""},
        {"Right ear", "Touch it to scan the ground around you.", ""},
        {"Left wrist", "Look at your wrist to check your health, objective and cargo.", ""},
        {"Pick up cargo", "Touch the cargo and hold Grip. With a case in one hand, pause behind your shoulder. One pulse means it fits. Release there to stow it.", ""},
        {"Backpack straps", "When walking or running, spread both arms with hands open or grip both straps at your chest. Choose Measure in Settings under Comfort to adjust your reach.", ""},
        {"Door, vehicle or terminal", "When X appears, reach out and slowly close one hand. Keep the other hand open.", ""},
        {"More gestures", "Open Controls for the full list. You can return to this guide at any time.", ""}};
}

core::ControlRow ControlWords(const core::ControlRow& row, core::UiLanguage language, core::MenuButton binding) {
    auto result = row;
    if (language == core::UiLanguage::Portuguese) {
        const auto match = std::ranges::find(kPortuguese, row.control, &ControlTranslation::key);
        if (match != std::end(kPortuguese)) result = match->text;
    }
    if (binding == core::MenuButton::LeftMenu) return result;
    const bool left = binding == core::MenuButton::LeftStick;
    const auto tr = [language](const char* en, const char* pt) { return core::UiText(language, en, pt); };
    if (row.control == "Menu button, short press")
        result.control = left ? tr("L3, short press", "L3, toque curto") : tr("R3, short press", "R3, toque curto");
    if (row.control == "Menu button, held about 1 s")
        result.control = left ? tr("L3, hold for 1 s", "L3, segure por 1 s") : tr("R3, hold for 1 s", "R3, segure por 1 s");
    if (left && row.control == "Left stick")
        result.world = tr("Walk where you look. Click for Menu. To sprint, swing both arms or press the original Menu button.",
                          "Ande na direção do olhar. Clique para abrir o Menu. Para correr, balance os braços ou aperte o botão Menu original.");
    if (!left && row.control == "Right stick")
        result.world = tr("Turn left or right. Click for Menu. Push down to crouch. To jump, raise both arms or press the original Menu button.",
                          "Gire para os lados. Clique para abrir o Menu. Empurre para baixo para agachar. Para pular, erga os braços ou aperte o botão Menu original.");
    if (!left && row.control == "Coffin board")
        result.world = tr("Steer with the left stick or lean (Experimental). Crouch while accelerating to boost. To jump, bend your knees and rise with both arms or press the original Menu button.",
                          "Vire com o analógico esquerdo ou incline-se (Experimental). Agache ao acelerar para o turbo. Para pular, agache e suba erguendo os braços ou aperte o botão Menu original.");
    if (row.control == "Take a vehicle apart")
        result.world = left ? tr("Beside the vehicle, hold the original Menu button and R3.", "Ao lado do veículo, segure o botão Menu original e R3.")
                            : tr("Beside the vehicle, hold the original Menu button and L3.", "Ao lado do veículo, segure o botão Menu original e L3.");
    return result;
}

std::span<const std::string_view> ControlPictures(std::string_view control, core::MenuButton binding) {
    if (binding == core::MenuButton::LeftMenu) return core::PicturesOf(control);
    const bool left = binding == core::MenuButton::LeftStick;
    if (control.starts_with("Menu button")) {
        static constexpr std::string_view l3[]{"LeftClick", "Panel"}, r3[]{"RightClick", "Panel"};
        return {left ? l3 : r3, control == "Menu button, short press" ? 2u : 1u};
    }
    if (control == "Take a vehicle apart") {
        static constexpr std::string_view l3[]{"Menu", "RightClick"}, r3[]{"Menu", "LeftClick"};
        return {left ? l3 : r3, 2};
    }
    return core::PicturesOf(control);
}

namespace {

using Slot = core::ControlSlot;
struct Captions {
    core::ControlMap map;
    core::UiLanguage language;
    std::string operator()(Slot key) const { return core::ControlLabel(map, key, language); }
};

// Keep the control table's stable English keys. Build sentences from logical controls so exchanging
// two buttons never replaces the same word twice, or changes a reference to an actual hand.
void CustomCopy(ControlEntry& row, std::string_view key, const Captions& c) {
    using enum core::ControlSlot;
    const bool pt = c.language == core::UiLanguage::Portuguese;
    if (key.starts_with("Menu button")) {
        row.control = c(Menu) + (key == "Menu button, short press" ? (pt ? ", toque curto" : ", short press") :
                                                                   (pt ? ", segure por 1 s" : ", hold for 1 s"));
        if (c.map.profile && (c.map.sources[0] == 0 || c.map.sources[0] == 13))
            row.world.insert(0, pt ? "Pressione o trackpad. " : "Press down on the trackpad. ");
    } else if (key == "Left stick") {
        row.control = c(Move);
        row.world = pt ? "Ande na direção do olhar. Para correr, use " + c(Sprint) + " ou balance os dois braços." :
                         "Walk where you look. Sprint with " + c(Sprint) + " or swing both arms.";
        row.menu = pt ? "Menu principal, listas e mapa. Para o D-pad, centralize o analógico e levante a mão esquerda até a orelha." :
                        "Main menu, lists and map. For the D-pad, center the stick and raise your left hand to your ear.";
    } else if (key == "Right stick") {
        row.control = c(Turn);
        row.world = pt ? "Gire para os lados. Empurre para baixo ou abaixe a cabeça para agachar. Para pular, use " + c(Jump) + "." :
                         "Turn left or right. Push down or lower your head to crouch. Jump with " + c(Jump) + ".";
        row.menu = pt ? "Equivale ao analógico direito do gamepad." : "Acts as the gamepad's right stick.";
    } else if (key == "Right A" || key == "Right B" || key == "Left X" || key == "Left Y") {
        const auto slot = key == "Right A" ? Confirm : key == "Right B" ? Back : key == "Left X" ? Interact : Weapon;
        row.control = c(slot);
        row.menu = pt ? "Equivale a " + row.menu + " no gamepad." : "Same as " + row.menu + " on the gamepad.";
        if (slot == Back) row.world = pt ? "Cancele uma ação ou feche o painel." : "Cancel an action or close the panel.";
        if (slot == Weapon)
            row.world = pt ? "Toque para sacar ou guardar. Para trocar de arma, segure " + c(GripLeft) + " e toque em " + c(Weapon) + "." :
                             "Tap to draw or holster. To switch weapons, hold " + c(GripLeft) + " and tap " + c(Weapon) + ".";
    } else if (key == "Door, vehicle or terminal") {
        row.world = pt ? "Use " + c(Interact) + " ou estenda uma mão e feche devagar. Mantenha a outra aberta." :
                         "Use " + c(Interact) + " or reach out and slowly close one hand. Keep the other hand open.";
    } else if (key == "Left ear") {
        row.world = pt ? "Segure " + c(GripLeft) + " junto à orelha esquerda para ver a bússola. Com as mãos vazias, marque com " + c(Fire) + "." :
                         "Hold " + c(GripLeft) + " at your left ear for the compass. With empty hands, mark with " + c(Fire) + ".";
        row.menu = pt ? "Use " + c(Move) + " como direcional. No mapa, mova para a esquerda para abrir a roda." :
                        "Use " + c(Move) + " as the D-pad. On the map, push left to open the wheel.";
    } else if (key == "Right ear") {
        row.world = pt ? "Leve a mão direita à orelha para escanear. Mantenha ali para usar " + c(Turn) + " como direcional." :
                         "Raise your right hand to your ear to scan. Keep it there to use " + c(Turn) + " as arrows.";
        row.menu = pt ? "Use " + c(Turn) + " como direcional." : "Use " + c(Turn) + " as the D-pad.";
    } else if (key == "Left wrist") {
        row.world = pt ? "Solte os gatilhos e Grips. Olhe o pulso esquerdo. Mova o " + c(Turn) + " para cima (Armas), baixo (Ferramentas) ou direita (Ações)." :
                         "Release triggers and Grips. Look at your left wrist. Tilt the " + c(Turn) + " up for Weapons, down for Tools or right for Actions.";
        row.menu = pt ? "No mapa, olhe o pulso e mova o " + c(Move) + " para a esquerda." :
                        "On the map, look at your wrist and tilt the " + c(Move) + " left.";
    } else if (key == "Wheel of items") {
        row.world = pt ? "Aponte com a mão direita ou use o " + c(Turn) + ". Confirme com " + c(GripRight) + " ou " + c(Weapon) +
                             ". Mude de aba com " + c(Confirm) + ". Use " + c(Interact) + " para virar a página ou pegar a ferramenta." :
                         "Point with your right hand or use the " + c(Turn) + ". Select with " + c(GripRight) + " or " + c(Weapon) +
                             ". Switch tabs with " + c(Confirm) + ". Use " + c(Interact) + " to turn pages or take the tool.";
    } else if (key == "Ladder or anchor") {
        row.world = pt ? "Mire com " + c(Aim) + " e coloque com " + c(Fire) + ". Golpe para baixo vale para âncoras e escadas no Imersivo." :
                         "Aim with " + c(Aim) + " and place with " + c(Fire) + ". A downward strike works with anchors and immersive ladders.";
    } else if (key == "Length of a ladder") {
        row.world = pt ? "Mude o tamanho com " + c(Interact) + " quando disponível. No Imersivo, afaste ou junte as mãos fechadas." :
                         "Change length with " + c(Interact) + " when available. In Immersive, spread both closed hands or bring them together.";
    } else if (key == "Ladder in both hands") {
        row.world = pt ? "No Imersivo, segure " + c(GripLeft) + " e " + c(GripRight) + ". Alinhe uma mão à frente da outra. Solte os dois para colocar." :
                         "In Immersive, hold " + c(GripLeft) + " and " + c(GripRight) + ". Line up one hand ahead of the other. Release both to place.";
    } else if (key == "Left hand on a ladder") {
        row.world = pt ? "No Imersivo, segure a escada com a esquerda, mire com a direita e solte " + c(GripLeft) + " para colocar." :
                         "In Immersive, hold the ladder in your left hand, aim with the right and release " + c(GripLeft) + " to place.";
    } else if (key == "Backpack") {
        row.world = pt ? "Segure as alças e afaste os braços, ou segure " + c(Weapon) + " para tirar ou recolocar a mochila." :
                         "Grab the straps and spread your arms, or hold " + c(Weapon) + " to take off or put on the backpack.";
    } else if (key == "Pod on the chest") {
        row.world = pt ? "Leve as mãos abertas à base, na altura do umbigo. Segure " + c(GripLeft) + " e " + c(GripRight) +
                             " sem mover as mãos por 1 s. Quando a cápsula acompanhar as mãos, embale devagar. Solte os dois para devolvê-la." :
                         "Start with open hands at belly button height. Squeeze " + c(GripLeft) + " and " + c(GripRight) +
                             ". Hold still for 1 s. Rock gently once the pod follows. Release both to put it back.";
    } else if (key == "Look far") {
        row.world = pt ? "Selecione em Ações na roda. Marque o centro da visão com " + c(Fire) + ". Outro botão fecha." :
                         "Choose this under Actions on the wheel. Mark the center with " + c(Fire) + ". Any other button closes it.";
    } else if (key == "Drink from the canteen") {
        row.world = pt ? "Segure " + c(GripLeft) + " e leve a mão esquerda à boca duas vezes. Ou escolha o cantil em Ferramentas e levante qualquer mão." :
                         "Hold " + c(GripLeft) + " and raise your left hand to your mouth twice. Or select the canteen under Tools and raise either hand.";
    } else if (key == "Triggers") {
        row.control = pt ? "Mira e disparo" : "Aim and fire";
        row.world = pt ? "Mire com " + c(Aim) + " ou " + c(GripRight) + ". Atire com " + c(Fire) + "." :
                         "Aim with " + c(Aim) + " or " + c(GripRight) + ". Fire with " + c(Fire) + ".";
        row.menu = c(Aim) + " → LT · " + c(Fire) + " → RT";
    } else if (key == "Reload") {
        row.world = pt ? "Ejete com " + c(Back) + ". Segure " + c(GripLeft) + " no quadril esquerdo. Encaixe o carregador e solte. No fuzil, puxe o ferrolho. A pistola já está pronta." :
                         "Eject with " + c(Back) + ". Hold " + c(GripLeft) + " at your left hip. Insert the magazine and release. Pull the bolt on the rifle. The pistol is ready.";
    } else if (key == "Gun away") {
        row.world = pt ? "Leve a mão direita ao quadril e aperte " + c(GripRight) + "." : "Move your right hand to your hip and press " + c(GripRight) + ".";
    } else if (key == "Spray") {
        row.world = pt ? "Segure " + c(GripRight) + " e aperte " + c(Fire) + ". Mire no tronco, na mochila ou na caixa na outra mão." :
                         "Hold " + c(GripRight) + " and press " + c(Fire) + ". Aim at your torso, backpack or a case in your other hand.";
    } else if (key == "Grenade") {
        row.world = pt ? "Mire com " + c(GripRight) + " e lance com " + c(Fire) + ". No modo imersivo, solte " + c(GripRight) + " durante o arremesso." :
                         "Aim with " + c(GripRight) + " and throw with " + c(Fire) + ". For immersive grenades, release " + c(GripRight) + " during the swing.";
    } else if (key == "Punch") {
        row.world = pt ? "Soque com a direita segurando " + c(GripRight) + " e " + c(Fire) + ". Com a esquerda, use " + c(GripLeft) + " e " + c(Aim) + "." :
                         "Punch with your right hand holding " + c(GripRight) + " and " + c(Fire) + ". For the left hand use " + c(GripLeft) + " and " + c(Aim) + ".";
    } else if (key == "Break free") {
        row.world = pt ? "Sacuda as mãos de um lado para o outro ou aperte várias vezes " + c(Back) + "." :
                         "Shake your hands back and forth or repeatedly press " + c(Back) + ".";
    } else if (key == "One grip" || key == "Both grips") {
        row.menu = c(GripLeft) + " → LB · " + c(GripRight) + " → RB";
        row.world += pt ? " Mão esquerda com " + c(GripLeft) + ", direita com " + c(GripRight) + "." :
                          " Use " + c(GripLeft) + " for the left hand and " + c(GripRight) + " for the right.";
    } else if (key == "Cargo list") {
        row.world = pt ? "Mantenha a mão direita aberta atrás da cintura. Escolha com o " + c(Turn) + " e pegue com " + c(GripRight) + ". Traga a mão à frente para fechar." :
                         "Hold your open right hand behind your waist. Select with the " + c(Turn) + " and grab with " + c(GripRight) + ". Bring your hand forward to close.";
    } else if (key == "Gun from the cargo") {
        row.world = pt ? "Segure a arma embalada com a direita e bata nela com a esquerda aberta. Guarde com " + c(Weapon) + "." :
                         "Hold the packed gun in your right hand and tap it with your open left hand. Holster with " + c(Weapon) + ".";
    } else if (key == "Vehicle visor") {
        row.world = pt ? "Segure " + c(GripLeft) + " junto à orelha esquerda para ver distâncias e marcações. Olhe para um ponto e toque em " + c(Interact) +
                             " quando puder marcar. Para ver o resumo, desative o visor completo em Conforto." :
                         "Hold " + c(GripLeft) + " by your left ear for distances and markers. Look at a spot and tap " + c(Interact) +
                             " when available. Turn off Full vehicle visor in Comfort for the compact compass.";
    } else if (key == "Pedals") {
        row.world = pt ? "Acelere com " + c(Fire) + ". Freie ou dê ré com " + c(Aim) + "." :
                         "Accelerate with " + c(Fire) + ". Brake or reverse with " + c(Aim) + ".";
    } else if (key == "Motorcycle handlebar" || key == "Truck lever") {
        const bool truck = key == "Truck lever";
        row.world = pt ? (truck ? "Mova a alavanca com a mão direita ou use o " : "Segure o guidão e gire ou use o ") + c(Move) + "." :
                         (truck ? "Move the lever with your right hand or steer with the " : "Turn the handlebars or steer with the ") + c(Move) + ".";
    } else if (key == "Coffin board") {
        row.world = pt ? "Vire com o " + c(Move) + " ou incline-se (Experimental). Agache ao acelerar para o turbo. Para pular, agache e suba erguendo os braços ou use " + c(Jump) + "." :
                         "Steer with the " + c(Move) + " or lean (Experimental). Crouch while accelerating to boost. To jump, bend your knees and rise with both arms or press " + c(Jump) + ".";
    } else if (key == "Cargo on the board") {
        row.world = pt ? "Quando houver carga disponível, reduza a velocidade. Baixe a mão aberta do controle que vibra. Aperte " +
                             c(GripLeft) + " com a esquerda ou " + c(GripRight) + " com a direita, ou " + c(Confirm) + "." :
                         "When cargo is offered, slow down. Lower your open hand on the side that vibrates. Squeeze " +
                             c(GripLeft) + " on the left or " + c(GripRight) + " on the right. Or press " + c(Confirm) + ".";
    } else if (key == "Take a vehicle apart") {
        row.world = pt ? "Ao lado do veículo, segure " + c(Sprint) + " e " + c(Jump) + " ao mesmo tempo." :
                         "Beside the vehicle, hold " + c(Sprint) + " and " + c(Jump) + " together.";
    } else if (key == "Climbing rope") {
        row.world = pt ? "Para subir, segure mais alto e puxe para baixo. Para descer, segure mais baixo e empurre para cima ou use o " + c(Move) + "." :
                         "Grip higher and pull down to climb. Grip lower and push up to descend or use the " + c(Move) + ".";
    }
}

}  // namespace

ControlEntry ControllerEntry(const core::ControlRow& original, const core::Fit& fit) {
    const auto map = fit.Controls();
    const bool simple = map.Simple();
    const auto binding = simple ? fit.MenuBinding() : core::MenuButton::LeftMenu;
    const auto row = ControlWords(original, fit.language(), binding);
    const auto key = original.control;
    ControlEntry entry{std::string(row.control), std::string(original.world == core::kSituation ? "" : row.world),
                       std::string(original.menu == "Nothing" ? "" : row.menu)};
    entry.wheel = key == "Left wrist" || key == "Wheel of items" || key == "Left Y";
    for (auto name : ControlPictures(key, binding)) {
        if (!simple) {
            const auto art = core::ControlNamed(name);
            if (art == core::ControlArt::BothClicks) {
                for (auto click : {core::ControlArt::LeftClick, core::ControlArt::RightClick})
                    entry.pictures.push_back(core::ControlName(core::PhysicalArt(click, map)));
                continue;
            }
            if (art != core::ControlArt::None) name = core::ControlName(core::PhysicalArt(art, map));
        }
        entry.pictures.push_back(name);
    }
    const Captions c{map, fit.language()};
    if (key == "Reload" && !fit.On(core::FitKey::AutoReload) && fit.On(core::FitKey::PhysicalReload)) {
        using enum core::ControlSlot;
        entry.world = fit.language() == core::UiLanguage::Portuguese
            ? "Ejete com " + c(Back) + ". Segure " + c(GripLeft) + " no quadril esquerdo. Empurre o carregador em linha reta para cima até encaixar e solte. No fuzil, puxe o ferrolho. A pistola já está pronta."
            : "Eject with " + c(Back) + ". Hold " + c(GripLeft) + " at your left hip. Push the magazine straight up until it clicks, then release. Pull the bolt on the rifle. The pistol is ready.";
    } else if (!simple) CustomCopy(entry, key, c);
    return entry;
}

std::vector<ControlEntry> PlayerGuide(const core::Fit& fit) {
    const auto language = fit.language();
    const bool pt = language == core::UiLanguage::Portuguese;
    const Captions c{fit.Controls(), language};
    const auto rows = GuideWords(language, fit.MenuBinding());
    std::vector<ControlEntry> guide;
    for (const auto& row : rows)
        guide.push_back({std::string(row.control), std::string(row.world), std::string(row.menu)});
    if (c.map.Simple()) return guide;
    using enum core::ControlSlot;
    for (auto& row : guide) {
        if (row.control == (pt ? "Centralizar" : "Recenter")) {
            row.world = pt ? "Olhe em frente. Aponte com a mão direita e use " + c(Fire) + " em Ajustes e depois em Centralizar. Aguarde Centralizado e feche com " + c(Back) + "." :
                             "Look ahead. Point with your right hand and use " + c(Fire) + " on Settings, then Recenter. Wait for Recentered and close with " + c(Back) + ".";
        } else if (row.control == (pt ? "Menu principal" : "Main menu")) {
            row.world = pt ? "Com as mãos baixas, mova o " + c(Move) + " para cima ou para baixo. Confirme com " + c(Confirm) + "." :
                             "Keep both hands down. Move the " + c(Move) + " up or down and confirm with " + c(Confirm) + ".";
            row.menu = pt ? "Para o direcional, centralize o analógico. Leve a mão esquerda à orelha e use o " + c(Move) + "." :
                            "For the D-pad, center the stick. Raise your left hand to your ear and use the " + c(Move) + ".";
        } else if (row.control == (pt ? "Este painel" : "This panel")) {
            row.world = pt ? "A pé, pressione " + c(Menu) + ". Segure para abrir o menu do jogo. Nas cenas, o jogo recebe o botão." :
                             "On foot, press " + c(Menu) + ". Hold for the game menu. During cutscenes, the game handles the button.";
        } else if (row.control == (pt ? "Roda de itens" : "Item wheel")) {
            row.world = pt ? "Mova o " + c(Turn) + " para cima (Armas), baixo (Ferramentas) ou direita (Ações). Volte ao centro." :
                             "Tilt the " + c(Turn) + " up for Weapons, down for Tools or right for Actions. Let it return to center.";
        } else if (row.control == (pt ? "Escolher um item" : "Choose an item")) {
            row.world = pt ? "Aponte com a mão direita ou use o " + c(Turn) + ". Confirme com " + c(GripRight) + " ou " + c(Weapon) + ". Mude de aba com " + c(Confirm) + "." :
                             "Point with your right hand or use the " + c(Turn) + ". Select with " + c(GripRight) + " or " + c(Weapon) + ". Change tabs with " + c(Confirm) + ".";
        } else if (row.control == (pt ? "Trocar de arma" : "Switch weapons")) {
            row.world = pt ? "Fora da roda, segure " + c(GripLeft) + " e toque em " + c(Weapon) + ". Toque só em " + c(Weapon) + " para sacar ou guardar." :
                             "With the wheel closed, hold " + c(GripLeft) + " and tap " + c(Weapon) + ". Tap " + c(Weapon) + " alone to draw or holster.";
        } else if (row.control == (pt ? "Pegar carga" : "Pick up cargo")) {
            row.world = pt ? "Segure com " + c(GripLeft) + " na mão esquerda ou " + c(GripRight) + " na direita. Com a caixa em uma mão, pare atrás do ombro. Uma vibração indica espaço. Solte ali para guardar." :
                             "Hold " + c(GripLeft) + " for the left hand or " + c(GripRight) + " for the right. With a case in one hand, pause behind your shoulder. One pulse means it fits. Release there to stow it.";
        } else if (row.control == (pt ? "Porta, veículo ou terminal" : "Door, vehicle or terminal")) {
            CustomCopy(row, "Door, vehicle or terminal", c);
        }
    }
    const auto hint = c.map.profile ? (pt ? "L indica esquerda e R, direita. Pressione o trackpad para Pad. Se o sistema emular Touch, use o perfil Quest no Player." :
                                            "L is left and R is right. Press down on the trackpad for Pad. For Touch emulation, select Quest in the Player.") :
                                      (pt ? "L indica esquerda e R indica direita. L3 e R3 são os cliques dos analógicos." :
                                            "L is left and R is right. L3 and R3 are the stick clicks.");
    guide.insert(guide.begin() + 1, ControlEntry{pt ? "Seus controles" : "Your controls",
        (pt ? "Painel · " + c(Menu) + "    Confirmar · " + c(Confirm) + "    Voltar · " + c(Back) :
              "Panel · " + c(Menu) + "    Confirm · " + c(Confirm) + "    Back · " + c(Back)) + "\n" + hint, ""});
    return guide;
}

}  // namespace ds2
