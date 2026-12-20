# ReBNout-1

Port experimental de **Burnout 2: Point of Impact** da Xbox original para Windows x64, por recompilação estática. Projeto independente, sem afiliação aos titulares do jogo.

**O jogo não está incluído.** Precisas da tua própria cópia da edição europeia. O primeiro arranque gera a biblioteca do jogo localmente.

## v0.3.0 — Remaster e HUD em alta resolução

O ZIP abre com **Style Remaster** em Direct3D 12. Em **Pause → Options → Graphics**, seleciona **Style** para alternar entre Remaster e Original. A escolha fica guardada e é independente do perfil de qualidade. O jogo mantém os 60 FPS e as regras de condução originais.

O conta-rotações, a agulha, as barras de boost e de Crash e a tipografia do HUD foram redesenhados com formas vetoriais. O jogo continua a controlar a posição, a velocidade, as mudanças e o enchimento das barras. Os ícones ainda sem desenho vetorial usam a tua cópia local. A Remaster também altera os materiais, o asfalto, os céus, as luzes, as sombras e os reflexos.

Para atualizar, extrai o ZIP completo numa **pasta nova**. Transfere apenas os dados do jogo em `assets` e, se quiseres manter as gravações, a pasta `hdd`. Deixa o novo executável gerar a sua própria `Burnout2.dll`. Mantém a pasta `compiler` do novo ZIP intacta.

## Como jogar

1. Descarrega o ZIP **win64** na [página de releases](https://github.com/fabioap-cpu/ReBNout-1/releases/latest).
2. Extrai o ZIP completo para uma pasta com permissões de escrita. Mantém as DLLs e a pasta `compiler` junto ao executável.
3. Coloca a imagem do disco Xbox em formato XISO com extensão .iso na pasta **assets**. Em alternativa, coloca aí o ficheiro **default.xbe** e as restantes pastas e ficheiros extraídos do disco.
4. Abre **Burnout2.exe**. Aguarda a preparação inicial e inicia o jogo quando estiver pronto. O ZIP inclui as ferramentas necessárias.
5. Durante uma corrida, abre **Pause → Options → Graphics**. Também podes aceder aos gráficos a partir das opções do menu principal.

## Edição de referência

Burnout 2: Point of Impact (Europe, En/Fr/De/Es/It), Xbox original. Title ID 41430019, XDK 5344. SHA-1 de default.xbe **4ef65eb6f21552fe442417ce0708873f292bb0fd**. Outras revisões não foram validadas.

## Gráficos

A lógica mantém o ritmo original de 60 FPS. As alterações gráficas são aplicadas e guardadas ao mudar de opção. Em pausa, **Quality** contém os perfis, o SSAA, a filtragem anisotrópica e as sombras. **Display** permite escolher a resolução até 3840 × 2160, o modo de janela e a escala interna.

| Perfil | Escala | SSAA | AF | Sombras |
|---|---:|---|---|---|
| Very Low | 50% | Off | Original | Off |
| Low | 75% | Off | Original | Off |
| Original | 100% | Off | Original | Original |
| Medium | 100% | Off | 4× | Original |
| High | 125% | 2× | 8× | Suaves |
| Very High | 150% | 2× | 16× | Suaves |
| Maximum | 200% | 4× | 16× | Suaves |

O ZIP começa em Medium, resolução automática, janela sem bordas e Direct3D 12. A escala e o SSAA partilham um limite de resolução interna para controlar o consumo de memória. Se houver quebras de desempenho, reduz o SSAA ou a escala.

## Controlos

Suporta comandos via SDL3 e teclado na porta 1 com a janela ativa.

| Tecla | Ação |
|---|---|
| W / S | Acelerar / travar |
| A / D | Direção |
| Setas | Direcional |
| Enter / Tab | Start e pausa / Back |
| Espaço / Esc ou Backspace | A / B |
| X / Y | X / Y |
| E / Q | Preto / branco |
| F / G | Premir os analógicos |

## Compatibilidade e desenvolvimento

Usa Windows x64, CPU compatível com x86-64-v2 e GPU com Direct3D 12 para a configuração predefinida. Testado em Windows 11 com Radeon RX 6800 XT. Os testes de diagnóstico percorreram segmentos das 30 pistas, incluindo quatro noturnas. O estilo Remaster utiliza comandos e geometria nativos do PC. O projeto conserva a interface com o jogo recompilado, a leitura dos formatos da Xbox e caminhos de compatibilidade. A cobertura dos testes é parcial e pode variar com o hardware.

Ver [compilação e distribuição](docs/BUILD.md) e [créditos](NOTICE.md).
