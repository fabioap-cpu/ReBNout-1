# Compilar em Windows x64

1. Instala Git, Visual Studio 2022 com desenvolvimento em C++, Windows SDK, LLVM com Clang e LLD, CMake 3.25 ou superior e Ninja. Instala Python 3.10 ou superior para gerar a geometria e os shaders. A distribuição usa também PowerShell. A opção BO2_NATIVE_RENDERER está ativa por omissão. Usa uma pasta de compilação nova para evitar opções antigas em cache.
2. Extrai a tua edição europeia para assets na raiz do projeto. Confirma que assets/default.xbe corresponde ao SHA-1 indicado no README.
3. Executa build.bat. O CMake obtém as dependências pela Internet. Mantém o ficheiro config/game.toml e o SDK adaptado. O resultado fica em out/build/release.
4. Executa release.bat para criar o pacote em dist. Para repetir, escolhe outra pasta com o argumento -OutputDirectory dist/teste2. Se usares um DXC externo, indica a pasta com as licenças em -VendorDirectory.
5. Antes de publicar, executa python scripts/verify-distribution.py . --kind source sobre a árvore Git preparada. O empacotamento verifica a pasta e o ZIP e escreve SHA256SUMS.txt.

Distribui apenas o ZIP auditado e a soma SHA-256. A pasta de compilação contém dados locais que devem ficar fora do repositório.

## Renderização e testes

A opção `BO2_NATIVE_RENDERER=ON` gera os materiais e as fases de desenho no diretório de compilação. O CMake prepara as rotinas de geometria para a edição europeia e gera o plano usado na primeira execução. A geração precisa do teu `default.xbe` local. Mantém o código gerado fora do Git.

A partir da raiz do projeto, em PowerShell, podes testar a fila de desenho, os materiais e o HUD sem instalar o jogo.

```powershell
powershell -NoProfile -File tests/run-cpu.ps1
```

Para testar uma parte de cada vez, acrescenta `-Test Native`, `-Test Queue` ou `-Test Hud`. Estes testes compilam o código de produção com dados sintéticos e verificam a troca de estilo, a manutenção dos estados e a cobertura dos instrumentos. A apresentação no monitor, as pistas e os efeitos em corrida exigem testes no jogo.

O estilo Remaster cria os desenhos do painel em Direct2D e gera dois níveis adicionais de textura. Os ficheiros HLSL em `sdk/runtime/gpu/burnout/remaster` definem as fases da cena. A opção Original mantém o desenho clássico. O modo de diagnóstico, a captura e os casos de compatibilidade continuam disponíveis no código. As texturas do disco, a lógica recompilada e o carregamento do XBE continuam a exigir a cópia do utilizador.
