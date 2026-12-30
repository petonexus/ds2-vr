# Death Stranding 2 VR · Caminho até a 1.0

[English](ROADMAP.md) · **Português do Brasil** · [Español](ROADMAP.es.md) · [简体中文](ROADMAP.zh-CN.md) · [日本語](ROADMAP.ja.md)

← [Visão geral do projeto](../README.pt-BR.md) · [Documentação](README.pt-BR.md)

**A meta da 1.0 é conseguir terminar a campanha inteira confortavelmente em VR, sem precisar pegar um gamepad.** Os botões e analógicos dos controles de VR fazem parte dessa experiência.

Este plano pode mudar. Posso acrescentar recursos, rever prioridades e mudar a ordem do trabalho conforme jogo, recebo relatos e avalio contribuições. As etapas indicam a direção atual. Ainda não há datas de lançamento definidas.

## Agora · Alpha

Testamos uma versão anterior da R47 por cerca de uma hora no visor. A [versão de teste da Alpha 2](https://github.com/petonexus/ds2-vr/tree/c9efc5118cd32af2513774ae2776270e43d152a7) traz um contador de FPS e uma forma de exibir a cena inteira para ler escolhas. Ainda precisamos testar essas mudanças no visor.

| Prioridade | Próximo teste | Como reconhecer uma melhoria |
| --- | --- | --- |
| Ler e selecionar escolhas | Conferir se a imagem inteira aparece automaticamente e se o gesto junto à orelha também funciona. | Dá para ler com os dois olhos, escolher uma única vez e voltar à cena. Só levantar a mão não seleciona nada. |
| Investigar a lentidão com muitas EPs | Repetir o trecho na versão atual. Comparar antes, durante e depois do encontro, inclusive com o jogo sem o mod. | Entendemos o que provoca a queda e conseguimos repetir o percurso no visor sem travamentos prolongados. |
| Entrar e sair do jogo | Instalar, carregar, salvar, sair, voltar e remover o mod. | O jogo e a sessão de VR encerram corretamente. O progresso continua acessível com e sem o mod. |

### O que sabemos sobre a queda de desempenho

Em um teste da R34, a taxa caiu de cerca de 30 para 8 pares de imagens reais por segundo. A queda durou quase dois minutos. Houve pausas de até 170 ms. Outra queda parecida ocorreu sem o grupo visível. A causa continua em aberto. Vamos comparar o tempo por quadro e, em VR, separar os pares originais dos quadros gerados e dos enviados ao OpenXR.

## A seguir · Conforto e continuidade

- **Imagem e câmera.** Investigar água mais escura em um olho, iluminação que acompanha a cabeça e cortes de câmera que desorientam. Comparar o mesmo trecho em Janela e Em volta.
- **Controles.** Passar do terminal ao mapa, voltar à primeira pessoa, entrar e sair de veículos e retomar o controle depois de uma pausa ou recarga. Registrar qualquer momento em que seja preciso recorrer a outro dispositivo.
- **Compatibilidade.** Comparar o mesmo percurso em diferentes placas, visores e runtimes. Priorizar RTX 5070, placas com menos VRAM e Radeon. Publicar as configurações testadas e os limites observados. Os requisitos mínimos ainda estão em aberto.

### Equilíbrio ao caminhar e correr

**Abrir os dois braços deve dar a mesma estabilidade que segurar as duas alças da mochila.** O jogador deve poder se firmar antes do aviso de desequilíbrio, sem apertar os controles, e manter o apoio enquanto estiver com os braços abertos.

Quem preferir as alças deve conseguir pegá-las junto ao peito mesmo com o balanço da corrida. Dar uma confirmação em cada mão quando ela segurar a alça, sem exigir que o jogador acompanhe o movimento da mochila.

Para comparar os gestos, percorrer o mesmo trecho com a mesma carga, andando e correndo. Testar os dois antes e durante a perda de equilíbrio. O balanço natural dos braços não deve acionar o apoio, e abrir os braços para se equilibrar não deve tirar a mochila.

## Em paralelo · Imersão

### Primeiro, fazer curvas com o corpo na prancha

Hoje o analógico esquerdo controla a direção. A prancha já reconhece gestos de turbo e salto. A proposta é permitir que o jogador incline o corpo para a esquerda ou para a direita para dosar a curva.

1. Começar com uma posição neutra confortável. Uma inclinação pequena faz uma curva suave. Voltar ao centro encerra a curva.
2. Permitir olhar para os lados, agachar para usar o turbo e saltar sem desviar da trajetória por acidente.
3. Dar prioridade ao analógico quando o jogador quiser corrigir a rota. Comparar uma reta e curvas abertas e fechadas, sentado e em pé.

### Depois, refinar os gestos mais usados

| Gesto | Resultado desejado |
| --- | --- |
| Consultar o peso no pulso | Mostrar o peso e a capacidade. Usar amarelo e vermelho conforme os alertas de carga do jogo, com um aviso em texto para quem não distingue as cores. |
| Interagir no quarto privado | Manter a visão em primeira pessoa e o olhar livre durante ações como beber. Ao terminar, deixar os comandos do quarto disponíveis novamente. |
| Mirar e trocar de alvo | Experimentar um pouco mais de inércia para sentir o peso da arma. Preservar a resposta ao trocar de alvo, a precisão do disparo e a estabilidade com as duas mãos. |
| Guardar carga | Perceber quando já dá para soltar a caixa na mochila sem esticar demais o braço. Continuar podendo largar e arremessar sem guardar por engano. |
| Coletar e equipar | Entender quando a mão está no alcance e quando o item na mão pode ser equipado. |
| Recarga manual | Fora do encaixe, o carregador deve parar ao tocar na arma, sem atravessá-la. Quando alinhado, deve entrar com resistência, travar no fim do curso e ficar preso ao ser solto. |
| Escalar e combater | Reduzir esforço e comandos acidentais em sequências repetidas. Preservar alternativas nos controles de VR. |

Se um gesto impedir o avanço ou tornar uma ação obrigatória desconfortável, ele passa a ter prioridade no caminho para a 1.0. As outras melhorias de imersão podem continuar depois dela.

## Beta · Da primeira sessão ao final da campanha

Registrar os trechos já percorridos no visor, sem spoilers, e voltar aos pontos que exigiram ajuda ou interromperam a partida. Conferir também se dá para carregar um save, tentar de novo após uma falha e continuar em outra sessão.

### Critério para a 1.0

Completar a campanha principal no visor, em uma configuração documentada, com os controles de VR. Confirmar que as escolhas obrigatórias são legíveis e que nenhum problema conhecido de controle, imagem, desempenho ou conforto impede concluir o percurso. Repetir os trechos corrigidos na versão candidata.

## Como ajudar

Use os modelos de [compatibilidade](https://github.com/petonexus/ds2-vr/issues/new?template=compatibility.md), [bug](https://github.com/petonexus/ds2-vr/issues/new?template=bug_report.md) ou [ideia](https://github.com/petonexus/ds2-vr/issues/new?template=proposal.md). Relatos de sucesso também ajudam. Escreva em inglês e indique a versão, o equipamento, o que tentou fazer e o que aconteceu. Se um gesto cansou ou você precisou de outro controle, conte em qual ação e como conseguiu continuar. Preserve a história e mantenha saves, gravações e dados pessoais em privado.
