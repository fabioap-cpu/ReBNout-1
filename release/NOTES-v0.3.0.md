## ReBNout-1 v0.3.0 — Remaster e HUD em alta resolução

O ZIP para Windows x64 abre com **Style Remaster** em Direct3D 12. Podes mudar para **Style Original** em **Pause → Options → Graphics**. O estilo é independente da resolução e do perfil de qualidade. A lógica de condução mantém os 60 FPS.

- O HUD ganhou desenhos vetoriais para os instrumentos, a agulha, os indicadores de boost e de Crash e a tipografia. O jogo continua a comandar posições, rotações, valores e preenchimentos. Alguns ícones continuam a usar os dados locais.
- A Remaster usa materiais em HLSL, reflexos, sombras em cascata e iluminação própria para as pistas. A submissão de geometria e dos estados de desenho usa uma fila nativa do PC.
- Os testes de diagnóstico cobriram segmentos das 30 pistas e dez cenários, incluindo Face Off, Pursuit, Crash, repetição e dois jogadores. Nessas execuções, os contadores registaram 67 738 412 desenhos de geometria pela fila nativa e zero pela via anterior. Foram também testados os instrumentos a 1080p e 4K e a troca de estilo.

Os percursos de teste usam uma versão instrumentada. A interface com a lógica recompilada, os leitores de formatos da Xbox e os caminhos de compatibilidade para outros casos continuam no projeto. A validação não estabelece equivalência visual integral com a consola.

### Como instalar

1. Extrai **ReBNout-1-v0.3.0-win64.zip** por completo numa pasta nova. Mantém a pasta `compiler` e as DLLs incluídas junto ao executável.
2. Coloca a tua cópia europeia do jogo em `assets`, como imagem XISO com extensão `.iso` ou como `default.xbe` com as restantes pastas do disco. Se estiveres a atualizar, podes copiar a pasta `hdd` com as tuas gravações.
3. Abre `Burnout2.exe`. No primeiro arranque, aguarda a compilação local e escolhe **Start**. Deixa o programa gerar a nova `Burnout2.dll`.

O jogo, os recursos do disco e a DLL gerada a partir do jogo ficam fora da distribuição. O ficheiro `SHA256SUMS.txt` permite confirmar a integridade do ZIP.
