# ReBNout-1

Port experimental de **Burnout 2: Point of Impact** da Xbox original para Windows x64, por recompilação estática. Projeto independente, sem afiliação aos titulares do jogo.

**O jogo não está incluído.** Precisas da tua própria cópia da edição europeia. O primeiro arranque gera a biblioteca do jogo localmente.

## v0.2.0 — Renderizador nativo Direct3D 12

Esta versão usa submissão direta de geometria, materiais em HLSL e um banco local de shaders. A lógica mantém os 60 FPS originais.

Extrai o ZIP completo numa pasta nova. Copia apenas a tua pasta de gravações hdd e os teus dados do jogo em assets. A primeira execução compila uma nova Burnout2.dll a partir da tua cópia europeia. Não reutilizes a DLL nem a pasta compiler da versão anterior.

A bateria de diagnóstico incluiu Face Off, Pursuit, provas para dois jogadores e a repetição de Crash. Os ensaios cobrem segmentos de jogo. Persistem caminhos de compatibilidade para recursos, comandos e estados gráficos não cobertos. A equivalência visual integral com a Xbox ainda está por demonstrar.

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

Usa Windows x64, CPU compatível com x86-64-v2 e GPU com Direct3D 12 para a configuração predefinida. Testado em Windows 11 com Radeon RX 6800 XT. A validação abrangeu menus, condução e opções em pausa. Faltam testes exaustivos de pistas, modos e hardware. Preserva a pasta hdd ao atualizar e consulta logs em caso de falha.

Ver [compilação e distribuição](docs/BUILD.md) e [créditos](NOTICE.md).
