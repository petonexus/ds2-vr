# ![Death Stranding 2 VR](docs/images/header.svg)

[English](README.md) · **Português** · [Español](README.es.md) · [简体中文](README.zh-CN.md) · [日本語](README.ja.md)

**Alpha 4**　Mod de VR gratuito e não oficial para *Death Stranding 2: On the Beach* no Steam. Carregue caixas com as duas mãos, consulte o pulso e dirija em primeira pessoa.

A Alpha 4 adiciona a inserção física opcional do carregador e melhora o retorno ao modo estéreo. A recarga assistida continua disponível. Esta versão ainda precisa ser testada em um headset físico.

Abra [Controles](docs/player/LEIA-ME.txt) no Player para personalizar 13 comandos. Meta Quest é o padrão. Valve Index é experimental. Você pode desfazer trocas, restaurar cada perfil pelo PC e compartilhar mapas em JSON. Os novos mapeamentos ainda precisam de testes em visores físicos.

No Player, abra **Início → Visor e controles → Botão Menu** para trocar a função de Menu com o clique do analógico esquerdo (L3) ou direito (R3). Salve e reabra o jogo. O padrão continua sendo o botão Menu do controle esquerdo.

No visor, abra **Ajustes → Experimental → Posicionar escada** para experimentar **Estabilizado** ou **Com a cabeça**. O modo **Imersivo** continua como padrão. A opção afeta só o posicionamento da escada.

O contador de FPS ficou menor e mais perto do centro. O mod reaproveita texturas e confere se há novas leituras de texto antes de reenquadrar as escolhas. As travadas perto dos enxames de EPs e nas estradas suspensas continuam em investigação.

A **Compatibilidade dos controles VR** vem ativada por padrão nas versões posteriores à Alpha 2.4. Se os controles vibrarem e o menu não responder depois de fechar o Guia com **B**, confira se a opção está ativa no Player em **Início → Visor e controles**. Se mudar o ajuste, salve e reabra o jogo.

Olhe para o pulso esquerdo para experimentar o tutorial da roda de equipamentos. Abra **Menu → Guia** para pular ou repetir.

**[▶ Assista ao trailer do mod em VR no YouTube](https://youtu.be/k7Zs30qusLo)**

**Nosso foco é uma experiência imersiva em VR.** A [meta para a versão 1.0](docs/ROADMAP.pt-BR.md) é que você consiga terminar a campanha com conforto usando apenas os dois controles de VR, combinando gestos, botões e analógicos.

O suporte dedicado a **gamepad** depende de uma contribuição da comunidade. Quem quiser implementá-lo pode [propor um esquema de controles](https://github.com/petonexus/ds2-vr/issues/new?template=proposal.md) e [enviar um pull request para avaliação](CONTRIBUTING.md#gamepad-support).

[FPS no visor](https://github.com/petonexus/ds2-vr-releases/blob/main/README.pt-BR.md#fps-em-vr) · [Como ler as escolhas](https://github.com/petonexus/ds2-vr-releases/blob/main/README.pt-BR.md#como-ler-uma-escolha) · [Atualizar o Player](https://github.com/petonexus/ds2-vr-releases/blob/main/README.pt-BR.md#remover-ou-atualizar)

## Escolha por onde começar

| Quero… | Comece aqui |
| --- | --- |
| <img src="docs/images/play.svg" width="24" height="24" align="center" alt="">&nbsp;**Jogar** | [Guia do Player](https://github.com/petonexus/ds2-vr-releases/blob/main/README.pt-BR.md#instalar-e-jogar) · [Versões](https://github.com/petonexus/ds2-vr-releases/releases) · [Controles](docs/LIVE.md) |
| <img src="docs/images/roadmap.svg" width="24" height="24" align="center" alt="">&nbsp;**Explorar** | [Roadmap até a 1.0](docs/ROADMAP.pt-BR.md) · [Problemas conhecidos](https://github.com/petonexus/ds2-vr-releases/blob/main/README.pt-BR.md#problemas-conhecidos) |
| <img src="docs/images/test.svg" width="24" height="24" align="center" alt="">&nbsp;**Testar** | [Guia de testes](docs/TESTING.md) · [Skill `$ds2-vr-test`](.agents/skills/ds2-vr-test/SKILL.md) · [Relatar compatibilidade](https://github.com/petonexus/ds2-vr/issues/new?template=compatibility.md) · Testes sem falhas também ajudam. |
| <img src="docs/images/feedback.svg" width="24" height="24" align="center" alt="">&nbsp;**Opinar** | [Ver issues](https://github.com/petonexus/ds2-vr/issues) · [Relatar erro](https://github.com/petonexus/ds2-vr/issues/new?template=bug_report.md) · [Sugerir melhoria](https://github.com/petonexus/ds2-vr/issues/new?template=proposal.md) |
| <img src="docs/images/build.svg" width="24" height="24" align="center" alt="">&nbsp;**Contribuir** | [Primeiros passos](docs/DEVELOPMENT.pt-BR.md) · [Compilar e testar](#compilar-e-testar) · [Skills](docs/DEVELOPMENT.pt-BR.md#skills-opcionais) |

> [!IMPORTANT]
> [Faça uma cópia dos saves](docs/SAVES.md) antes de jogar. Algumas cenas cortam o texto das escolhas. Evite confirmar uma opção que não consiga ler.

> [!WARNING]
> **VRAM na Alpha 2** · Recomendamos **16 GB ou mais**. A imagem pode piscar ou apresentar falhas e engasgos em qualquer placa. **De 12 a menos de 16 GB**, comece com [Ultra Performance](https://github.com/petonexus/ds2-vr-releases/blob/main/README.pt-BR.md#ultra-performance) e gráficos no **Baixo**. **De 10 a menos de 12 GB**, o uso com esses ajustes é experimental. Abaixo de 10 GB, ainda não testamos e não recomendamos por enquanto.
>
> No teste com a RTX 4080 SUPER de 16 GB a 72 Hz e **tudo no Baixo**, o consumo total da placa ficou em **8,07 GiB de VRAM em média**, com **pico de 8,31 GiB**. Ainda não testamos uma placa de 8 GB. Se estiver fluido, [suba um ajuste por vez](https://github.com/petonexus/ds2-vr-releases/blob/main/README.pt-BR.md#como-ajustar-a-imagem) e compare o mesmo trecho.
>
> Se experimentar em uma placa de 10 ou 12 GB, [conte como foi](https://github.com/petonexus/ds2-vr/issues/new?template=compatibility.md). Testes sem falhas também ajudam.

<details>
<summary><strong>Compatibilidade, equipamento e idiomas</strong></summary>

- Testamos uma versão anterior da R47 (`aa9eb66`) por cerca de uma hora no visor. Ainda falta validar a campanha completa e os requisitos mínimos de vídeo.
- **Configuração da R47 anterior.** Steam `1.10.89.0`, Windows 11, RTX 4080 SUPER de 16 GB, Quest 3 a 90 Hz, VDXR e controles Touch. O suporte à Radeon é experimental. Placas Intel ainda não têm suporte.
- Nos dois [testes curtos da Alpha 2 a 72 Hz](https://github.com/petonexus/ds2-vr-releases/blob/main/README.pt-BR.md#configuração-testada), usamos Ultra Performance na mesma placa.
- **Player e painel de VR.** Português do Brasil e inglês. Confira as notas da versão que você vai instalar.

</details>

## Compilar e testar

Rode as oito suítes de testes independentes na raiz do repositório com CMake 3.20 ou superior e um compilador C++20. Você pode testar sem jogo, visor ou OpenXR.

```sh
cmake -S cmake/core-only -B out/core -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build out/core --config Release
ctest --test-dir out/core -C Release --output-on-failure --no-tests=error
```

[Documentação](docs/README.pt-BR.md) · [Compilação no Windows](docs/BUILD.md) · [Mapa do código](docs/BUILD.md#source-map) · [Guia de contribuição](CONTRIBUTING.md)

---

[**Petonexus**](https://github.com/petonexus) · [GPL-3.0-or-later](LICENSE) · [Créditos de terceiros](THIRD_PARTY.md) · [Licença do jogo](https://store.steampowered.com/eula/3280350_eula_0)
