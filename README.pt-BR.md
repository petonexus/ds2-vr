# Death Stranding 2 VR

[English](README.md) · **Português do Brasil** · [Español](README.es.md) · [简体中文](README.zh-CN.md) · [日本語](README.ja.md)

[Roadmap](docs/ROADMAP.pt-BR.md) · [Versões do Player](https://github.com/petonexus/ds2-vr-releases/releases) · [Controles](docs/LIVE.md) · [Como contribuir](CONTRIBUTING.md)

Mod gratuito e não oficial de realidade virtual para a edição de *Death Stranding 2: On the Beach* no Steam para Windows. Ande em primeira pessoa, pegue cargas, consulte o pulso e dirija com os controles de movimento.

A **R47 · Alpha 1** tem como foco testar a compatibilidade. Este repositório contém o mod para Windows, os dois launchers, testes e ferramentas de compilação. Os [pacotes do Player](https://github.com/petonexus/ds2-vr-releases/releases) ficam em outro repositório.

> [!IMPORTANT]
> O mod usa os saves normais do jogo. Guarde uma cópia antes de jogar. Algumas cenas cortam o texto das escolhas e mostram só o direcional, mesmo em Janela. Evite confirmar uma opção que você não consegue ler.

## Quero jogar

1. Consulte o [guia do Player](https://github.com/petonexus/ds2-vr-releases/blob/main/README.pt-BR.md) e as [notas da versão](https://github.com/petonexus/ds2-vr-releases/releases). Quando o pacote estiver disponível, escolha em **Assets** o ZIP do mod que contém `DS2 VR Player.exe` e `LEIA-ME.txt`. Os arquivos automáticos “Source code” são para desenvolvimento.
2. Feche o jogo, confira a conta do Steam, aguarde a sincronização e [guarde uma cópia dos saves](docs/SAVES.md). Confira o SHA-256 nas notas da versão. Extraia o ZIP fora da pasta do jogo e siga o `LEIA-ME.txt` para instalar ou remover o mod.
3. Conecte o visor OpenXR e os controles. Na GeForce, comece em **Balanced**. Para reduzir a resolução, escolha **Leve**. Deixe a geração externa de quadros desligada. No visor, use **Ajustes → Centralizar**. Pare se sentir desconforto.

Se o Windows estiver em português, o Player, o launcher Dev e o painel de VR começam em português do Brasil. Em qualquer outro idioma, inclusive se a detecção falhar, começam em inglês. A escolha salva tem prioridade. Para trocar, use o seletor no topo do launcher ou **Ajustes → Conforto → Idioma** no visor.

### O que já foi testado

O teste em uma compilação anterior da R47 (`aa9eb66`) cobriu cerca de uma hora no visor, com uma entrega, combate, mapa e salvamento manual. Confira nas notas da versão os testes feitos no pacote que você baixar. Ainda falta validar a campanha inteira.

| Item | Configuração de referência |
| --- | --- |
| Jogo | Steam `1.10.89.0` no Windows 11, Direct3D 12 |
| PC | Core i5-13400F, 64 GB de RAM, RTX 4080 SUPER de 16 GB |
| VR | Quest 3 a 90 Hz, Virtual Desktop OpenXR (VDXR) e controles Touch |
| Imagem | Native Framegen, principalmente Balanced, até 1792 × 2016 por olho |

**Ainda não há GPU ou quantidade mínima de VRAM confirmada.** A RTX 5070 e outras configurações precisam de testes. O suporte às Radeon usa AMD FSR e é experimental. Placas Intel ainda não têm suporte.

### Controles e problemas conhecidos

- A pé, toque em Menu no controle esquerdo para abrir o painel de VR. Segure para abrir o menu do jogo. Dentro de um menu, segure Menu por um segundo para abrir o painel de VR.
- **O menu não responde ao analógico?** Deixe o analógico esquerdo voltar ao centro, mantenha a mão esquerda junto à orelha esquerda e mova o mesmo analógico. Ele vira o direcional (D-pad). Não precisa apertar o Grip. Nos menus, o mesmo vale para a mão e o analógico direitos.
- **Apareceu só o ícone do direcional?** O gesto não recupera o texto das opções. Conte se olhar para a frente muda o corte, sem dar spoilers.
- A imagem pode ficar cortada em alguns ângulos e a água pode parecer mais escura em um dos olhos. **Performance** usa o modo experimental One Eye e pode gerar falhas de imagem em movimento.

No Player, abra **Como jogar** para pesquisar gestos em português. Veja também a [lista de problemas conhecidos](https://github.com/petonexus/ds2-vr-releases/blob/main/README.pt-BR.md).

## Quero ajudar

| Objetivo | Onde começar |
| --- | --- |
| Saber o que está previsto para a 1.0 | [Roadmap](docs/ROADMAP.pt-BR.md) com testes da campanha, desempenho e novos gestos |
| Contar como foi o teste no visor, mesmo se tudo funcionou | [Relato de compatibilidade](https://github.com/petonexus/ds2-vr/issues/new?template=compatibility.md) |
| Relatar uma falha ou sugerir uma melhoria | [Issues](https://github.com/petonexus/ds2-vr/issues) e [guia de contribuição](CONTRIBUTING.md) |
| Entender os controles | [Tabela usada pelo painel VR](docs/LIVE.md) |
| Testar sem jogo ou visor | [Seis testes independentes](README.md#build-and-test) sobre visão, mãos e movimento |
| Compilar o mod ou o Player | [Guia de desenvolvimento para Windows](docs/BUILD.md) |
| Encontrar a parte certa do código | [Organização das camadas](src/README.md) |
| Fazer a primeira contribuição ou usar um agente | [Fluxo de desenvolvimento](docs/DEVELOPMENT.pt-BR.md), [AGENTS.md](AGENTS.md) e [quatro skills opcionais](docs/DEVELOPMENT.pt-BR.md#skills-opcionais) |

Ao relatar um problema, inclua a versão do jogo e do mod, a GPU, o que tentou fazer e o que aconteceu. Se o defeito for de imagem, mencione o visor, o runtime OpenXR, os Hz, o modo de geração, a escala e o olho afetado. Evite spoilers e dados pessoais. Mantenha saves, gravações e ZIPs de diagnóstico privados. O projeto recebe código, documentação e relatos em inglês.

## Autoria e licença

Projeto mantido por Marco ([petonexus](https://github.com/petonexus)). A suavização das mãos, o giro em passos e os testes relacionados aproveitam o trabalho anterior do Marco no Trails VR.

A licença padrão do projeto é [GPL-3.0-or-later](LICENSE). Alguns arquivos têm avisos específicos, como `GPL-3.0-only`. Consulte os cabeçalhos e os [créditos de terceiros](THIRD_PARTY.md).

Leia o [contrato de licença do jogo](https://store.steampowered.com/eula/3280350_eula_0) antes de usar o mod ou contribuir. Este projeto de fãs é independente e não tem vínculo com Kojima Productions, Sony Interactive Entertainment ou Nixxes. As marcas pertencem aos respectivos titulares.
