# RetroMod 0.9.1 — base de criação de mods

O primeiro incremento da série 0.9 é **headless**. A sessão mantém uma
imagem original imutável e outra editável, com undo/redo, reset,
importação atômica de patches e histórico de tamanho limitado (até 64 MiB
de diferenças; 64 transações por padrão). Não precisa de SDL nem de ROM
comercial para os testes.

## Comandos

Os offsets abaixo são **exemplos fictícios**: escolha endereços realmente
observados no Resource Lab. O formato é determinado por `.ips` ou `.bps`
na saída; na importação, pelo cabeçalho.

```sh
# Editar bytes (um ou mais pares offset/hex)
./build/cmake/retrolab mod edit base.gba mod.bps 0x100 1234 0x200 abcd

# Trocar uma cor RGB555: offset base da paleta, índice, R G B (0..31)
./build/cmake/retrolab mod color base.gba cor.bps 0x1000 3 31 12 0

# Alterar tile 8x8 bruto, 4 ou 8 bpp: 64 índices de paleta em hexadecimal,
# cada índice com dois dígitos (aqui todos 01).
./build/cmake/retrolab mod tile base.gba tile.bps 0x2000 4 "$(printf '01%.0s' {1..64})"

# Gerar patch a partir de duas imagens locais de igual tamanho
./build/cmake/retrolab mod diff base.gba modificado.gba meu-mod.bps

# Aplicar em uma NOVA cópia; o comando recusa qualquer saída já existente
./build/cmake/retrolab mod apply base.gba meu-mod.bps nova-copia.gba

# Executar a cópia modificada diretamente em memória, sem gravar ROM
./build/cmake/retrolab mod preview base.gba meu-mod.bps --steps 50
```

Offsets são decimais ou prefixados com `0x`; endereços canônicos da ROM
GBA (0x08000000–0x09FFFFFF) são convertidos para offsets. Tiles usam
índices de paleta, não cores RGB: 4bpp guarda dois pixels por byte (nibble
inferior primeiro), 8bpp guarda um. RGB555 usa a ordem nativa little-endian.
As edições são feitas apenas em recursos *brutos* de endereço conhecido:
um bloco comprimido não pode ser tratado como tiles descomprimidos.

## Formatos e segurança

- IPS: cabeçalho, registros literais/RLE, offsets de 24 bits e fim EOF;
  alterações limitadas aos primeiros 16 MiB. O offset reservado EOF é
  tratado com um registro que começa no byte anterior. IPS não verifica a
  versão original; confira-a antes de aplicar.
- BPS: cabeçalho BPS1 e ações SourceRead/TargetRead na exportação linear;
  importa também SourceCopy e TargetCopy, inclusive sobreposição válida.
  Valida CRC32 da fonte, resultado e patch antes de devolver sucesso.
- Limites: ROM até 32 MiB; exportação/importação de tamanho fixo nesse
  incremento. Arquivos truncados, CRC inválido, referências inválidas e
  expansão são rejeitados. A aplicação retorna nova imagem, sem tocar a
  original. O CLI cria exclusivamente novos arquivos.
- Exportações locais são ignoradas pelo Git. Compartilhe apenas patches
  que tenha direito de distribuir; nenhuma ROM é enviada pelo RetroLab.

Referências do formato (implementação própria):
[especificação BPS por byuu](https://floating.muncher.se/byuu/bps/bps_spec.html)
e [IPS de ZeroSoft](https://zerosoft.zophar.net/ips.php).

## Próximas etapas

Integração visual com Resource Lab, seleção de origem confirmada de
gráficos/paletas, preview e undo no Studio, importação de spritesheets,
recursos comprimidos e expansão de ROM quando apropriado. A 0.9.1 não
promete edição de todo tipo de recurso ou mod automático para qualquer jogo.

Validação inicial: 16/16 testes Linux headless e 16/16 com ASan/UBSan
(detecção de vazamentos desativada porque o sandbox não permite ptrace).
Inclui fixtures binárias independentes com CRC, rejeição de patches
malformados, roundtrip de tiles/paletas, proteção contra sobrescrita
e execução de preview por CLI. Validação macOS/SDL pendente porque
o Mac estava offline.
