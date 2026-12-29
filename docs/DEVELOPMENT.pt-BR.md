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

Você deve ver seis testes. Se algum falhar, anote a primeira falha, a versão do compilador e a configuração. Como exercício, leia `TestOnlyWhenAllowed` em [snap_turn_tests.cpp](../tests/unit/core/snap_turn_tests.cpp). Ele cobre a volta do giro com o analógico ainda inclinado. Experimente a direção oposta e confira se soltar e inclinar de novo produz um único giro.

## Onde mexer e como testar

| Mudança | Por onde começar | Primeiro teste |
| --- | --- | --- |
| Giro, mãos ou projeção dos olhos | [Núcleo](../src/core) e [testes](../tests/unit/core) | Escolha um [teste independente](../cmake/core-only/CMakeLists.txt) que cubra o comportamento. |
| Comandos ou ajuda no visor | [Gesto junto à orelha](../src/core/ear_pad.h), [controles](LIVE.md) e [textos do painel](../src/ds2/panel_copy.cpp) | No Windows, rode `python tools/vrdev.py test '^ear_pad$'`. |
| Player, Dev ou sugestões de configuração | [Player](../tools/player) e [Dev](../tools/launcher) | Siga os [testes dos launchers](../.agents/skills/ds2-vr-player/SKILL.md#choose-checks-from-the-root). |
| Imagem, integração ou inicialização | [Arquitetura](ARCHITECTURE.md) e [mapa do código](BUILD.md#source-map) | No Windows, procure o teste com `python tools/vrdev.py test --list`. |
| Compatibilidade de hardware | [Modelo de relato](../.github/ISSUE_TEMPLATE/compatibility.md) | Informe equipamento, versões, configurações e o que observou no visor. |

O projeto completo para Windows exige [outras ferramentas](BUILD.md#test-prerequisites). Você pode deixar o caminho do jogo em branco e usar uma pasta de testes fora do repositório. A primeira compilação completa pode baixar dependências. Mantenha configurações locais, dados do jogo e gravações em privado.

## Exemplo de investigação

Um jogador relata que o analógico parou de funcionar e só aparece o ícone do direcional. Separe as duas dúvidas.

**O menu visível recebe comandos?** Centralize o analógico, mantenha a mão junto à orelha do mesmo lado e mova esse analógico de novo. Nos menus, isso funciona dos dois lados, sem apertar o Grip. Consulte os [testes do gesto](../tests/unit/core/ear_pad_tests.cpp). Com posições simuladas, teste a entrada com o analógico inclinado, a volta ao centro, o próximo comando e a saída. Preserve o movimento normal longe da orelha.

**O texto das escolhas aparece?** Anote o modo de cena, o ângulo, o olho afetado e se olhar para a frente faz o texto voltar. O gesto envia comandos de direcional. Ele não recupera o texto cortado. Evite confirmar uma opção ilegível. Mantenha essa questão em aberto até conferir a imagem na situação afetada.

Se for uma falha de controle, escreva um teste pequeno, observe a falha, altere a camada responsável e repita o comando. Depois confira a interação vizinha. Para mudanças de texto, revise inglês e português em janela pequena e em tamanho normal. Confira o uso do teclado e se a escolha do idioma persiste.

## Antes de abrir um pull request

1. Execute os [testes da área](BUILD.md#choosing-a-check). No Windows, `check unit` é parcial, `check` pode reaproveitar resultados e `check all` repete a bateria completa no ambiente configurado. Sem o jogo, a comparação com o executável pode ser omitida.
2. Revise `git diff`, `git diff --cached` e `git status --short`. Confira espaços com `git diff --check` e `git diff --cached --check`. Inclua só os arquivos da mudança e preserve o trabalho de outras pessoas.
3. Preencha o [modelo de pull request](../.github/pull_request_template.md) em inglês. Inclua exemplo mínimo, comandos, resultados novos e reaproveitados, testes omitidos e a próxima verificação no equipamento. Evite spoilers e dados privados.
4. A [verificação automática](../.github/workflows/portable-core.yml) cobre os seis testes em Linux e Windows nos pull requests para a main. A revisão inclui também os resultados do projeto completo e do visor quando necessários. A [preparação e publicação do Player](https://github.com/petonexus/ds2-vr-releases/blob/main/RELEASING.md) é uma etapa separada.

## Skills opcionais

Leia primeiro o [AGENTS.md](../AGENTS.md). Cada skill tem um guia em Markdown em [`.agents/skills/`](../.agents/skills) e metadados opcionais de interface. Abra o projeto numa ferramenta compatível e selecione a skill pelo nome. Também dá para abrir o `SKILL.md` indicado e seguir os passos manualmente, sem instalação global nem acesso a serviços privados.

| Skill | Exemplo de pedido |
| --- | --- |
| [`$ds2-vr-issue`](../.agents/skills/ds2-vr-issue/SKILL.md) | Converta este relato sem dados pessoais em um rascunho de issue e um teste. Mantenha tudo local. |
| [`$ds2-vr-check`](../.agents/skills/ds2-vr-check/SKILL.md) | Teste esta mudança no giro com os seis testes independentes e indique o que falta conferir. |
| [`$ds2-vr-player`](../.agents/skills/ds2-vr-player/SKILL.md) | Revise a dica do menu em inglês e português com os launchers de teste. |
| [`$ds2-vr-bench`](../.agents/skills/ds2-vr-bench/SKILL.md) | Leia os resultados locais e diga se dá para comparar essas duas rodadas. Mantenha o jogo fechado. |

Para outra pessoa retomar o trabalho, registre o comportamento, a revisão do código, como reproduzir, o resultado e uma dúvida em aberto. Mantenha arquivos de diagnóstico e gravações em privado. Consulte os guias de [saves](SAVES.md) e [segurança](../SECURITY.md).
