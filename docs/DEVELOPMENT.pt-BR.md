# Do relato de um jogador à revisão do código

[English](DEVELOPMENT.md) · [Instruções do repositório](../AGENTS.md) · [Compilação no Windows](BUILD.md) · [Como contribuir](../CONTRIBUTING.md)

Comece pelo [repositório do código](https://github.com/petonexus/ds2-vr). Dá para contribuir com um teste que usa só alguns números. O [repositório de distribuição](https://github.com/petonexus/ds2-vr-releases) reúne o Player, os guias de uso e as versões para baixar.

## Os primeiros dez minutos

1. Consulte os [modelos de relato](../.github/ISSUE_TEMPLATE). Escolha um comportamento, defina como verificar o resultado e o que precisa continuar funcionando.
2. Confira `git status --short --branch` e as alterações locais. Para contribuir, crie uma branch no seu fork. Execute os comandos na raiz do repositório.
3. Com CMake 3.20 ou superior e um compilador C++20, rode os comandos abaixo. Eles funcionam sem jogo, visor, conta ou bibliotecas adicionais.

```sh
cmake -S cmake/core-only -B out/core -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build out/core --config Release
ctest --test-dir out/core -C Release --output-on-failure --no-tests=error
```

Você deve ver oito testes. Se algum falhar, anote a primeira falha, a versão do compilador e a configuração. Como exercício, leia `TestOnlyWhenAllowed` em [snap_turn_tests.cpp](../tests/unit/core/snap_turn_tests.cpp). Ele cobre a volta do giro com o analógico ainda inclinado. Experimente a direção oposta e confira se soltar e inclinar de novo produz um único giro.

## Onde mexer e como testar

| Mudança | Por onde começar | Primeiro teste |
| --- | --- | --- |
| Giro, mãos ou projeção dos olhos | [Núcleo](../src/core) e [testes](../tests/unit/core) | Escolha um [teste independente](../cmake/core-only/CMakeLists.txt) que cubra o comportamento. |
| Comandos ou ajuda no visor | [Gesto junto à orelha](../src/core/ear_pad.h), [controles](LIVE.md) e [textos do painel](../src/ds2/panel_copy.cpp) | No Windows, rode `python tools/vrdev.py test '^ear_pad$'`. |
| Player, Dev ou sugestões de configuração | [Player](../tools/player) e [Dev](../tools/launcher) | Siga os [testes dos launchers](../.agents/skills/ds2-vr-player/SKILL.md#choose-checks-from-the-root). |
| Imagem, integração ou inicialização | [Arquitetura](ARCHITECTURE.md) e [mapa do código](BUILD.md#source-map) | No Windows, procure o teste com `python tools/vrdev.py test --list`. |
| Compatibilidade de hardware | [Modelo de relato](../.github/ISSUE_TEMPLATE/compatibility.md) | Informe equipamento, versões, configurações e o que observou no visor. |

O projeto completo para Windows exige [outras ferramentas](BUILD.md#test-prerequisites). Você pode deixar o caminho do jogo em branco e usar uma pasta de testes fora do repositório. A primeira compilação completa pode baixar dependências. Mantenha configurações locais, dados do jogo e gravações em privado.

Para conferir a contagem de quadros e o enquadramento, rode `ctest --test-dir out/core -C Release -R "^(fps_meter|screen)$" --no-tests=error --output-on-failure` depois de compilar o núcleo. Os [testes do contador](../tests/unit/core/fps_meter_tests.cpp) usam um relógio simulado. Os [testes da tela](../tests/unit/core/screen_tests.cpp) projetam os cantos nos dois olhos. Confira o desenho e a detecção de texto separadamente no Windows.

## Exemplo de investigação

Um jogador relata que o analógico parou de funcionar e só aparece o ícone do direcional. Separe as duas dúvidas.

**O menu visível recebe comandos?** Centralize o analógico, mantenha a mão junto à orelha do mesmo lado e mova esse analógico de novo. Nos menus, isso funciona dos dois lados, sem apertar o Grip. Consulte os [testes do gesto](../tests/unit/core/ear_pad_tests.cpp). Com posições simuladas, teste a entrada com o analógico inclinado, a volta ao centro, o próximo comando e a saída. Preserve o movimento normal longe da orelha.

**O texto das escolhas aparece?** Anote a versão, o modo de cena, o ângulo e o olho afetado. Na versão de teste de cenas, confira se a imagem inteira aparece sozinha ou ao manter a mão junto à orelha com o analógico centralizado. Evite confirmar uma opção ilegível. Ainda é preciso conferir o resultado na cena afetada com o visor.

Para simular, rode `python tools/vrdev.py test '^(scene_show|screen|hud_scan|region_ring|live_vr_return_choice_(window|around))$'`. A [detecção](../src/render/hud_scan.cpp) orienta a [decisão de mostrar a imagem inteira](../src/ds2/scene_show.cpp). O [teste no simulador](../tests/live/vr_return_test.cpp) verifica quatro marcadores coloridos em cada olho, a posição fixa da tela ao desviar o olhar, o controle neutro e a volta ao modo escolhido. No estado da VR, `scene_read` distingue `none`, `edge`, `labels` e `ear`. Esse campo indica o pedido. `scene_read_shown` indica o motivo da última tela de leitura enviada com brilho completo ou `none` após a troca de imagem. `scene_read_frames` conta os quadros de leitura aceitos desde que a VR iniciou. Ainda é preciso conferir a legibilidade no visor.

Se for uma falha de controle, escreva um teste pequeno, observe a falha, altere a camada responsável e repita o comando. Depois confira a interação vizinha. Para mudanças de texto, revise inglês e português em janela pequena e em tamanho normal. Confira o uso do teclado e se a escolha do idioma persiste.

## Como conferir os FPS no visor

Ative **Mostrar FPS em VR** em Imagem no Player ou em Ajustes → Desempenho no visor. Percorra o mesmo trecho curto em cada modo. Anote os três números juntos, a frequência em Hz, o visor, a versão e o modo. Registre à parte a saída do OFXR pelo F6. O [guia do Player](player/LEIA-ME.txt) explica cada coluna.

Rode `python tools/vrdev.py test '^(fps_meter|fps_card|fps_overlay|vr_photo|live_vr_return_fps_(plain|native|external))$'`. O [contador](../src/core/fps_meter.cpp) usa o tempo decorrido. A [exibição](../src/ds2/fps_overlay.cpp) reaproveita o espaço da foto. O [simulador](../tests/live/vr_return_test.cpp) verifica a posição nos dois olhos, os modos de geração, a troca de idioma e a volta dos menus. Os FPS do simulador dependem do relógio de teste e da carga do computador. Meça o desempenho com o visor real.

## Antes de abrir um pull request

1. Execute os [testes da área](BUILD.md#choosing-a-check). No Windows, `check unit` é parcial, `check` pode reaproveitar resultados e `check all` repete a bateria completa no ambiente configurado. Sem o jogo, a comparação com o executável pode ser omitida.
2. Revise `git diff`, `git diff --cached` e `git status --short`. Confira espaços com `git diff --check` e `git diff --cached --check`. Inclua só os arquivos da mudança e preserve o trabalho de outras pessoas.
3. Preencha o [modelo de pull request](../.github/pull_request_template.md) em inglês. Inclua exemplo mínimo, comandos, resultados novos e reaproveitados, testes omitidos e a próxima verificação no equipamento. Evite spoilers e dados privados.
4. A [verificação automática](../.github/workflows/portable-core.yml) cobre os oito testes em Linux e Windows nos pull requests para a main. A revisão inclui também os resultados do projeto completo e do visor quando necessários. A [preparação e publicação do Player](https://github.com/petonexus/ds2-vr-releases/blob/main/RELEASING.md) é uma etapa separada.

## Skills opcionais

Leia primeiro o [AGENTS.md](../AGENTS.md). Cada skill tem um guia em Markdown em [`.agents/skills/`](../.agents/skills) e metadados opcionais de interface. Abra o projeto numa ferramenta compatível e selecione a skill pelo nome. Também dá para abrir o `SKILL.md` indicado e seguir os passos manualmente, sem instalação global nem acesso a serviços privados.

| Skill | Exemplo de pedido |
| --- | --- |
| [`$ds2-vr-issue`](../.agents/skills/ds2-vr-issue/SKILL.md) | Converta este relato sem dados pessoais em um rascunho de issue e um teste. Mantenha tudo local. |
| [`$ds2-vr-check`](../.agents/skills/ds2-vr-check/SKILL.md) | Teste esta mudança no giro com os oito testes independentes e indique o que falta conferir. |
| [`$ds2-vr-player`](../.agents/skills/ds2-vr-player/SKILL.md) | Revise a dica do menu em inglês e português com os launchers de teste. |
| [`$ds2-vr-bench`](../.agents/skills/ds2-vr-bench/SKILL.md) | Leia os resultados locais e diga se dá para comparar essas duas rodadas. Mantenha o jogo fechado. |

Para outra pessoa retomar o trabalho, registre o comportamento, a revisão do código, como reproduzir, o resultado e uma dúvida em aberto. Mantenha arquivos de diagnóstico e gravações em privado. Consulte os guias de [saves](SAVES.md) e [segurança](../SECURITY.md).
