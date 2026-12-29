# Death Stranding 2 VR

[English](README.md) · [Versões do Player](https://github.com/petonexus/ds2-vr-releases/releases) · [Controles](docs/LIVE.md) · [Como contribuir](CONTRIBUTING.md)

Mod gratuito e não oficial de realidade virtual para a edição de *Death Stranding 2: On the Beach* no Steam para Windows. Ande em primeira pessoa, pegue cargas, consulte o pulso e dirija com os controles de movimento.

A **R47 · Alpha 2** traz um contador opcional de FPS no visor e uma forma de ver a cena inteira quando o texto das escolhas fica cortado. Este repositório contém o mod para Windows, os dois launchers, testes e ferramentas de compilação. Os [pacotes do Player](https://github.com/petonexus/ds2-vr-releases/releases) ficam em outro repositório.

> [!IMPORTANT]
> O mod usa os saves normais do jogo. Guarde uma cópia antes de jogar. Algumas cenas cortam o texto das escolhas e mostram só o direcional, mesmo em Janela. Evite confirmar uma opção que você não consegue ler.

## Quero jogar

1. Consulte o [guia do Player](https://github.com/petonexus/ds2-vr-releases/blob/main/README.pt-BR.md) e as [notas da versão](https://github.com/petonexus/ds2-vr-releases/releases). Quando o pacote estiver disponível, escolha em **Assets** o ZIP do mod que contém `DS2 VR Player.exe` e `LEIA-ME.txt`. Os arquivos automáticos “Source code” são para desenvolvimento.
2. Feche o jogo, confira a conta do Steam, aguarde a sincronização e [guarde uma cópia dos saves](docs/SAVES.md). Confira o SHA-256 nas notas da versão. Extraia o ZIP fora da pasta do jogo e siga o `LEIA-ME.txt` para instalar ou remover o mod. Se o novo Player mostrar **Versão anterior**, confira a versão e a pasta, clique em **Remover** e confirme. Clique em **Instalar** para atualizar. O Player preserva uma `version.dll` desconhecida.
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

- **Para ver os FPS durante o jogo**, ative **Imagem → Mostrar FPS em VR** no Player ou **Ajustes → Desempenho → Mostrar FPS em VR** no visor. O contador começa desligado. Feche o painel e espere cerca de um segundo. No canto superior direito, veja os pares originais, os quadros gerados pelo mod e os enviados ao OpenXR. O [guia do Player](docs/player/LEIA-ME.txt) explica como ler os números. O recurso estreou na Alpha 2.
- Para subir com o analógico, desative **Cordas e escadas com as mãos** em **Ajustes → Conforto** nesta versão. **Duas mãos nas bordas** só afeta a subida pela borda de um obstáculo.
- A pé, toque em Menu no controle esquerdo para abrir o painel de VR. Segure para abrir o menu do jogo. Dentro de um menu, segure Menu por um segundo para abrir o painel de VR.
- **O menu não responde ao analógico?** Deixe o analógico esquerdo voltar ao centro, mantenha a mão esquerda junto à orelha esquerda e mova o mesmo analógico. Ele vira o direcional (D-pad). Não precisa apertar o Grip. Nos menus, o mesmo vale para a mão e o analógico direitos.
- **Apareceu só o ícone do direcional?** Esta versão experimental pode mostrar a cena inteira em uma tela plana ao detectar opções cortadas. Em cenas em tempo real, você também pode pedir essa imagem. Olhe para a frente e mantenha a mão junto à orelha do mesmo lado, com o analógico centralizado e sem apertar o Grip. Espere conseguir ler as opções antes de mexer no analógico. Solte-o e abaixe a mão. O modo anterior deve voltar alguns segundos depois que as opções sumirem. O recurso ainda precisa de teste no visor e não faz parte do pacote original da Alpha 1.
- A imagem pode ficar cortada em alguns ângulos e a água pode parecer mais escura em um dos olhos. **Performance** usa o modo experimental One Eye e pode gerar falhas de imagem em movimento.

No Player, abra **Como jogar** para pesquisar gestos em português. Veja também a [lista de problemas conhecidos](https://github.com/petonexus/ds2-vr-releases/blob/main/README.pt-BR.md).

## Quero ajudar

| Objetivo | Onde começar |
| --- | --- |
| Relatar uma falha ou sugerir uma melhoria | [Issues](https://github.com/petonexus/ds2-vr/issues) e [guia de contribuição](CONTRIBUTING.md) |
| Entender os controles | [Tabela usada pelo painel VR](docs/LIVE.md) |
| Testar sem jogo ou visor | [Oito testes independentes](README.md#build-and-test) sobre visão, mãos, movimento, FPS e enquadramento |
| Compilar o mod ou o Player | [Guia de desenvolvimento para Windows](docs/BUILD.md) |
| Encontrar a parte certa do código | [Organização das camadas](src/README.md) |
| Fazer a primeira contribuição ou usar um agente | [Fluxo de desenvolvimento](docs/DEVELOPMENT.pt-BR.md), [AGENTS.md](AGENTS.md) e [quatro skills opcionais](docs/DEVELOPMENT.pt-BR.md#skills-opcionais) |

Ao relatar um problema, inclua a versão do jogo e do mod, a GPU, o que tentou fazer e o que aconteceu. Se o defeito for de imagem, mencione o visor, o runtime OpenXR, os Hz, o modo de geração, a escala e o olho afetado. Evite spoilers e dados pessoais. Mantenha saves, gravações e ZIPs de diagnóstico privados. O projeto recebe código, documentação e relatos em inglês.

## Autoria e licença

Projeto mantido por Marco ([petonexus](https://github.com/petonexus)). A suavização das mãos, o giro em passos e os testes relacionados aproveitam o trabalho anterior do Marco no Trails VR.

A licença padrão do projeto é [GPL-3.0-or-later](LICENSE). Alguns arquivos têm avisos específicos, como `GPL-3.0-only`. Consulte os cabeçalhos e os [créditos de terceiros](THIRD_PARTY.md).

Leia o [contrato de licença do jogo](https://store.steampowered.com/eula/3280350_eula_0) antes de usar o mod ou contribuir. Este projeto de fãs é independente e não tem vínculo com Kojima Productions, Sony Interactive Entertainment ou Nixxes. As marcas pertencem aos respectivos titulares.
