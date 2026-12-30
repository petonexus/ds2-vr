# Death Stranding 2 VR · Documentação

[English](README.md) · **Português** · [Español](README.es.md) · [简体中文](README.zh-CN.md) · [日本語](README.ja.md)

[Projeto](../README.pt-BR.md) · [Roadmap](ROADMAP.pt-BR.md) · [Guia do Player](https://github.com/petonexus/ds2-vr-releases/blob/main/README.pt-BR.md)

**Confira a versão.** O guia do Player pode descrever uma alpha mais recente. Para um ZIP específico, use o manual incluído nele e o commit indicado nas notas da versão.

## Primeira contribuição

Experimente o [exercício de giro](DEVELOPMENT.pt-BR.md#os-primeiros-dez-minutos) com CMake e um compilador C++20. Não precisa do jogo nem de visor. Também dá para ajudar sem compilar, relatando um teste ou melhorando uma instrução.

| Objetivo | Por onde começar |
| --- | --- |
| <img src="images/test.svg" width="22" height="22" alt="" align="center"> **Enviar um relato** | [Teste no visor](DEVELOPMENT.pt-BR.md#teste-no-visor) · [Compatibilidade](https://github.com/petonexus/ds2-vr/issues/new?template=compatibility.md) · [Erro](https://github.com/petonexus/ds2-vr/issues/new?template=bug_report.md) · [Sugestão](https://github.com/petonexus/ds2-vr/issues/new?template=proposal.md) |
| <img src="images/build.svg" width="22" height="22" alt="" align="center"> **Localizar o código** | [Mapa do código](BUILD.md#source-map) · [Arquitetura](ARCHITECTURE.md) |
| <img src="images/play.svg" width="22" height="22" alt="" align="center"> **Mudar um gesto** | [Seguir um comando pelo código](ARCHITECTURE.md#follow-a-gesture) · [Conferir os controles](LIVE.md#control-table) |
| <img src="images/feedback.svg" width="22" height="22" alt="" align="center"> **Revisar textos** | [Arquivos da interface](ARCHITECTURE.md#interface-text-and-settings) · [Checklist do Player](../.agents/skills/ds2-vr-player/SKILL.md) · [Revisar guias](DEVELOPMENT.pt-BR.md#mudanças-na-documentação) |
| <img src="images/build.svg" width="22" height="22" alt="" align="center"> **Compilar no Windows** | [Preparar o ambiente](BUILD.md#full-development-build) · [Escolher um teste](BUILD.md#choosing-a-check) · [Gerar o pacote](BUILD.md#package-the-player) |
| <img src="images/roadmap.svg" width="22" height="22" alt="" align="center"> **Preparar um PR** | [Como contribuir](../CONTRIBUTING.md) · [Demonstração da funcionalidade](../CONTRIBUTING.md#show-the-feature-in-action) · [Skills opcionais](DEVELOPMENT.pt-BR.md#skills-opcionais) · [Modelo de PR](../.github/pull_request_template.md) |

## Quais arquivos afetam a compilação ou o pacote?

- A [tabela de controles](LIVE.md#editing-the-guide) alimenta o painel de VR e o Player. Preserve os nomes das linhas e confira a tradução e as ilustrações.
- Os guias em [português](player/LEIA-ME.txt) e [inglês](player/README.txt) entram no ZIP. O [empacotador](../tools/player_package.py) preenche a versão e os hashes. Confira os [testes dos dois guias](../tools/tests/test_player_package.py).
- O [mapa de hooks](hooks/1.10.89.0.md) corresponde à versão em [game.toml](../game.toml). O [verificador](../tools/signatures.py) compara a tabela com o código.

Antes de jogar, [faça uma cópia dos saves](SAVES.md). Ao relatar problemas em público, omita dados pessoais, logs, gravações e saves. Para problemas sensíveis, siga o [guia de segurança](../SECURITY.md).
