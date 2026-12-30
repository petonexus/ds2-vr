#include "ds2/panel_copy.h"

#include <algorithm>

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
    {"Left ear", {"Orelha esquerda", "Leve a mão esquerda à orelha e segure o Grip para ver a bússola e as marcações. Solte ou abaixe a mão para ocultá-las. Você ainda pode andar.", "O analógico vira o D-pad. No mapa, mova para a esquerda para abrir a roda."}},
    {"Right ear", {"Orelha direita", "Leve a mão direita à orelha para escanear o terreno. Mantenha a mão ali para usar o analógico como direcional. O esquerdo ainda controla a caminhada.", "O analógico direito vira o D-pad. Não precisa apertar o Grip."}},
    {"Left wrist", {"Pulso esquerdo", "Solte os dois Grips e os gatilhos. Olhe o pulso esquerdo. Do centro, mova o analógico direito para cima (Armas), para baixo (Ferramentas) ou à direita (Ações).", "No mapa, olhe o pulso e mova o analógico esquerdo à esquerda para a roda."}},
    {"Wheel of items", {"Roda de itens", "Solte o analógico direito. Aponte com a mão direita ou mova o analógico. Confirme com Grip direito ou Y. A muda de aba. X vira a página ou pega a ferramenta na caixa.", "Nenhuma ação."}},
    {"Jump with the body", {"Pular com o corpo", "Erga os braços acima da cabeça, mesmo correndo ou com uma arma sem mirar. Ao aterrissar, a câmera mantém a altura e só as mãos aparecem.", "Nenhuma ação."}},
    {"Ladder or anchor", {"Escada ou âncora", "Mire com o gatilho esquerdo e coloque com o direito. Golpe para baixo vale para âncoras e escadas no Imersivo. Modos em Ajustes → Experimental.", "Nenhuma ação."}},
    {"Length of a ladder", {"Tamanho da escada", "Na prévia, X muda o tamanho quando disponível. No modo Imersivo, afaste as mãos fechadas para alongar ou junte para encurtar.", "Nenhuma ação."}},
    {"Ladder in both hands", {"Escada com as duas mãos", "No modo Imersivo, segure os dois Grips para ver a prévia. Alinhe uma mão à frente da outra para mirar. Solte os dois Grips para colocar.", "Nenhuma ação."}},
    {"Left hand on a ladder", {"Mão esquerda na escada", "No modo Imersivo, segure a escada com a esquerda para ver a prévia. Mire com a direita e solte o Grip esquerdo para colocar.", "Nenhuma ação."}},
    {"Backpack", {"Mochila", "Segure as alças e mantenha os braços afastados para tirar a mochila. Você também pode segurar Y para tirar ou colocar a mochila.", "Nenhuma ação."}},
    {"Pod on the chest", {"Cápsula no peito", "Segure a base da cápsula com as duas mãos. Espere até que ela acompanhe o movimento e embale devagar. Abra as mãos para devolver a cápsula.", "Nenhuma ação."}},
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
        case ImmersiveGrenades: return {"Granadas imersivas", "Grip mira e gatilho lança. Ative para soltar o Grip durante o arremesso."};
        case ThrowStrength: return {"Força do arremesso", "Em 100%, a granada sai na velocidade da mão no modo imersivo."};
        case WristAlways: return {"Pulso sempre visível", "Desative para ver o painel do pulso só quando olhar para ele."};
        case GlovesOnly: return {"Só luvas", "A pé, o corpo fica oculto e as mãos continuam visíveis."};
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

}  // namespace ds2
