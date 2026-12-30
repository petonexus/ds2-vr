# Do relato de um jogador à revisão do código

[Documentação](README.pt-BR.md) · [English](DEVELOPMENT.md) · [Instruções do repositório](../AGENTS.md) · [Compilação no Windows](BUILD.md) · [Como contribuir](../CONTRIBUTING.md)

Comece com um [teste em C++](#os-primeiros-dez-minutos), [melhore a documentação](#mudanças-na-documentação) ou [relate um teste no visor](https://github.com/petonexus/ds2-vr/issues/new?template=compatibility.md). Para baixar e instalar o mod, consulte o [guia do Player](https://github.com/petonexus/ds2-vr-releases/blob/main/README.pt-BR.md).

## Os primeiros dez minutos

1. Trabalhe na raiz do [repositório do código](https://github.com/petonexus/ds2-vr). Confira as alterações locais com `git status --short --branch`. Para contribuir, crie uma branch no seu fork.
2. [Compile e rode os testes independentes](../README.pt-BR.md#compilar-e-testar) com CMake 3.20 ou superior e um compilador C++20. As oito suítes devem passar. Se alguma falhar, anote a primeira falha, a versão do compilador e a configuração antes de editar.
3. Abra `TestOnlyWhenAllowed` em [snap_turn_tests.cpp](../tests/unit/core/snap_turn_tests.cpp). O teste já cobre o caso de fechar o menu com o analógico inclinado para a **direita**. Acrescente o caso da **esquerda**, com um novo estado e a [configuração padrão](../src/core/snap_turn.h).

Chame `UpdateSnapTurn(state, config, stick_x, allowed)` uma vez por linha, mantendo o mesmo estado. Use `Require` para conferir o valor de `applied_degrees` no resultado.

| Ação | `stick_x` | `allowed` | Valor esperado de `applied_degrees` |
| --- | --- | --- | --- |
| Inclinar o analógico para a esquerda no menu | `-1.0f` | `false` | `0` |
| Fechar o menu sem soltar o analógico | `-1.0f` | `true` | `0` |
| Soltar o analógico | `0.0f` | `true` | `0` |
| Inclinar de novo para a esquerda | `-1.0f` | `true` | `-45` |
| Manter o analógico inclinado | `-1.0f` | `true` | `0` |

Compile e rode apenas essa suíte. O nome do alvo no CMake é `snap_turn_tests` e o nome do teste no CTest é `snap_turn`.

```sh
cmake --build out/core --config Release --target snap_turn_tests
ctest --test-dir out/core -C Release -R "^snap_turn$" --output-on-failure --no-tests=error
```

O resultado esperado é uma suíte aprovada. Com o gerador do Visual Studio, é normal o CMake avisar que ignorou `CMAKE_BUILD_TYPE`. A compilação usa `--config Release`.

O exercício verifica um comportamento que já existe. Ao corrigir um bug, reproduza primeiro a falha com dados simulados e repita o mesmo caso depois da correção.

## Mudanças na documentação

Siga as instruções como se fosse a primeira vez. Confira a prévia do Markdown, abra os links alterados e compare as traduções. Depois use a [lista de revisão do PR](#antes-de-abrir-um-pull-request). Alguns arquivos também afetam o mod e o pacote.

- Os guias em [português](player/LEIA-ME.txt) e [inglês](player/README.txt) entram no ZIP. Atualize os dois, preserve os campos entre chaves e rode `python -m unittest tools.tests.test_player_package` na raiz do repositório. Esse teste usa arquivos fictícios.
- A [tabela de controles](LIVE.md#editing-the-guide) aparece no mod. Confira a tabela e a tradução conforme as instruções abaixo.

## Onde mexer e como testar

| Mudança | Por onde começar | Primeiro teste |
| --- | --- | --- |
| Giro, rastreamento ou projeção | [Núcleo](../src/core) e [testes unitários](../tests/unit/core) | A [compilação independente](../cmake/core-only/CMakeLists.txt) cobre `core`, `projection`, `head_anchor`, `snap_turn`, `hand_smoothing` e `hand_grab`. |
| FPS e enquadramento das cenas | [Contador de quadros](../tests/unit/core/fps_meter_tests.cpp) e [posição da tela](../tests/unit/core/screen_tests.cpp) | `fps_meter` usa um relógio simulado e `screen` projeta os cantos da tela nos dois olhos. Ambas as suítes são independentes. |
| Direcional nos menus | [Gesto junto à orelha](../src/core/ear_pad.h) e [testes](../tests/unit/core/ear_pad_tests.cpp) | No Windows, rode `python tools/vrdev.py test '^ear_pad$'`. |
| Guia de controles no visor | [Tabela em inglês](LIVE.md) e [texto em português](../src/ds2/panel_copy.cpp) | O CMake lê a tabela. Preserve os marcadores e as colunas. No Windows, rode `python tools/vrdev.py test '^controls$'`. |
| Player, Dev ou sugestões de configuração | [Player](../tools/player) e [Dev](../tools/launcher) | Siga os [testes dos launchers](../.agents/skills/ds2-vr-player/SKILL.md#choose-checks-from-the-root). Confira nos dois idiomas se o foco do teclado funciona e se o texto cabe em uma janela estreita. |
| Imagem, integração ou inicialização | [Arquitetura](ARCHITECTURE.md) e [mapa do código](BUILD.md#source-map) | No Windows, `python tools/vrdev.py test --list` lista os testes disponíveis. Use o nome escolhido no lugar de `ear_pad` no comando acima. |

Depois da compilação independente, rode as duas suítes de FPS e enquadramento juntas. Confira o desenho e a detecção das opções separadamente no Windows.

```sh
ctest --test-dir out/core -C Release -R "^(fps_meter|screen)$" --no-tests=error --output-on-failure
```

Antes de usar `vrdev.py`, siga o [guia do Windows](BUILD.md#full-development-build). No arquivo privado `local.toml`, defina `lab_dir` como uma pasta fora do repositório em que você possa gravar. A pasta `lab/` do repositório contém código. Você pode omitir `game_dir`. Até o comando `test --list` configura o projeto e pode baixar dependências.

## Exemplo de investigação

Um jogador relata que o analógico parou de funcionar e só aparece o ícone do direcional. Separe as duas dúvidas.

**Dá para ler as opções?** Se só aparece o ícone, evite confirmar uma escolha. Anote a versão, o modo de cena, o olho afetado, a direção do olhar e se olhar para a frente muda o corte. Em uma cena em tempo real na Alpha 2, confira se a imagem inteira aparece sozinha. Se preciso, olhe para a frente e mantenha uma das mãos junto à orelha do mesmo lado, com o analógico centralizado e o Grip solto. Espere conseguir ler as opções antes de mover o analógico. Confira a legibilidade nos dois olhos e se a visão anterior volta depois que as opções somem.

**Quando o menu está legível, ele responde?** Deixe o analógico esquerdo voltar ao centro, mantenha a mão esquerda junto à orelha esquerda e mova esse analógico de novo. Nos menus, a mão e o analógico direitos funcionam da mesma forma junto à orelha direita. Deixe o Grip solto.

Nos [testes do gesto](../tests/unit/core/ear_pad_tests.cpp), `Entering` verifica que, ao levantar a mão com o analógico inclinado, o direcional só responde depois que o analógico volta ao centro e se move de novo. `Leaving` verifica se o jogador permanece parado, sem girar, ao baixar a mão com o analógico inclinado. Ambos usam posições simuladas e cobrem apenas os comandos.

No Windows, teste em conjunto a [detecção das opções](../src/render/hud_scan.cpp), a [lógica das cenas](../src/ds2/scene_show.cpp) e os [casos do simulador](../tests/live/vr_return_test.cpp).

```powershell
python tools/vrdev.py test '^(scene_show|screen|hud_scan|region_ring|live_vr_return_choice_(window|around))$'
```

O simulador verifica quatro marcadores coloridos em cada olho, a posição fixa da tela ao virar a cabeça, os controles em repouso antes da escolha e a volta ao modo anterior. A leitura do texto real ainda precisa de teste no visor. Para distinguir um pedido de uma imagem enviada, consulte os [campos de estado da VR](../src/ds2/vr_report.cpp).

| Campo | Significado |
| --- | --- |
| `scene_read` | Pedido atual de exibição da imagem inteira. Pode ser `none`, `edge`, `labels` ou `ear`. |
| `scene_read_shown` | Motivo da última tela de leitura enviada com brilho completo. Volta a `none` quando o mod envia a próxima imagem em outro modo. |
| `scene_read_frames` | Total de quadros de leitura aceitos desde o início da sessão de VR. |

## Como conferir os FPS no visor

No Player, escolha **Imagem → Mostrar FPS em VR**. No visor, use **Ajustes → Desempenho → Mostrar FPS em VR**. Feche o painel e aguarde um segundo em primeira pessoa. Percorra o mesmo trecho curto em cada modo. Anote **Originais**, **Gerados** e **Enviados** junto com a frequência em Hz, o visor, a versão e o modo. O [guia do Player](player/LEIA-ME.txt) explica as contagens. Com OFXR, **Gerados** mostra `--`. Registre a leitura do F6 à parte.

No Windows, rode os testes do [contador](../src/core/fps_meter.cpp), da [exibição dos FPS](../src/ds2/fps_overlay.cpp) e das fotos no pulso. A exibição dos FPS reaproveita o espaço da foto.

```powershell
python tools/vrdev.py test '^(fps_meter|fps_card|fps_overlay|vr_photo|live_vr_return_fps_(plain|native|external))$'
```

O [simulador](../tests/live/vr_return_test.cpp) verifica a posição nos dois olhos, os modos de geração de quadros, a troca de idioma e a volta dos menus. Os FPS dependem do relógio simulado e da carga do computador. Meça o desempenho no visor real.

## Teste no visor

Para usar `$ds2-vr-test` sem compilar, descreva o que você percebeu e peça um roteiro curto para o seu controle e visor. Também dá para seguir o [guia de testes](TESTING.md) ou escolher um dos [roteiros em português e inglês](../tools/launcher/rehearsals) sem usar uma skill.

Se a imagem perde nitidez ao passar por uma placa, jogue como de costume. Quando acontecer, anote em qual olho percebeu a falha, para onde estava olhando e quanto tempo levou até marcar. Se estiver confortável, passe pela mesma placa mais uma vez. Compare ficar parado, virar a cabeça e caminhar. Mantenha os ajustes e confira os [FPS no mesmo trecho](#como-conferir-os-fps-no-visor). Se quiser gravar vídeo, faça isso em outra passagem.

- **Player** usa os saves da campanha. [Guarde uma cópia](SAVES.md#before-the-first-vr-session) antes de jogar. Em **Ajustes → Relatório → Marcar problema agora**, confira se a contagem aumentou. Se precisar de um relatório, salve o ZIP antes da próxima abertura e mantenha o arquivo privado. Consulte o [guia do Player](player/LEIA-ME.txt).
- **Dev** usa uma cópia isolada no laboratório. Em **Sessão → Roteiros**, marque só o que conseguiu observar. Uma marca antiga pode continuar na lista. Confira a sessão e o horário antes de associar o problema à versão atual.

Um relato útil seria “Em duas de três passagens, só o olho esquerdo perdeu nitidez quando virei para a direita. A imagem voltou ao olhar para a frente. Marquei uns cinco segundos depois.” Inclua a versão, o equipamento e os ajustes. Deixe em branco o que não conseguiu verificar.

## Antes de abrir um pull request

1. Para o exercício, compile e rode de novo [as oito suítes](../README.pt-BR.md#compilar-e-testar). Para outras mudanças, escolha os [testes que cobrem o comportamento](BUILD.md#choosing-a-check). A [verificação automática](../.github/workflows/portable-core.yml) roda as suítes independentes em Linux e Windows nos pull requests para a `main`.
2. Revise `git status --short`, `git diff` e `git diff --cached`. Rode `git diff --check` e `git diff --cached --check`. Inclua só os arquivos da mudança no commit e envie a branch ao seu fork.
3. Abra um pull request para `petonexus/ds2-vr:main`. Preencha o [modelo](../.github/pull_request_template.md) em inglês. Dê um exemplo curto do antes e depois. Em mudanças de código, informe comandos, compilador e configuração. Separe os resultados novos e reaproveitados das falhas e dos testes omitidos. Indique o que ainda depende do simulador ou do visor.

Se você criou uma funcionalidade ou mudou algo que o jogador vê ou sente, [mostre como funciona](../CONTRIBUTING.md#show-the-feature-in-action). Inclua um link para um vídeo curto no YouTube ou em outra plataforma. Outra opção é descrever um teste reproduzível com o resultado esperado e o observado.

Mantenha [saves](SAVES.md), logs, gravações brutas e dados pessoais em privado. Evite spoilers. Para relatos sensíveis, consulte as [orientações de segurança](../SECURITY.md).

## Skills opcionais

Leia primeiro o [AGENTS.md](../AGENTS.md). Selecione a skill pelo nome em uma ferramenta compatível ou siga os passos do `SKILL.md` manualmente. Não precisa instalar nada globalmente.

| Skill | Exemplo de pedido |
| --- | --- |
| [`$ds2-vr-issue`](../.agents/skills/ds2-vr-issue/SKILL.md) | Prepare um relato de bug com estes passos sem dados pessoais e proponha um teste de regressão. Guarde o rascunho localmente. |
| [`$ds2-vr-check`](../.agents/skills/ds2-vr-check/SKILL.md) | Rode as suítes independentes para esta mudança no giro e indique o que falta testar. |
| [`$ds2-vr-test`](../.agents/skills/ds2-vr-test/SKILL.md) | Prepare um [roteiro de teste](TESTING.md) para uma travada durante a caminhada. Quero saber o que medir no visor e como marcar o problema no Player. |
| [`$ds2-vr-player`](../.agents/skills/ds2-vr-player/SKILL.md) | Confira a nova dica de menu em inglês e português do Brasil com os testes dos launchers. |
| [`$ds2-vr-bench`](../.agents/skills/ds2-vr-bench/SKILL.md) | Compare os resultados destes dois testes já registrados na minha pasta externa. Mantenha o jogo fechado. |
