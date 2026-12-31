# ARM7TDMI: primeira entrega da v0.2

## Revisão da v0.1

A suíte original passou em GCC 14.2. O decoder anterior rejeitava todos os opcodes fora do pequeno subconjunto antes de avaliar a condição. Em ARM, uma condição falsa suprime a execução; agora a CPU incrementa PC e ordinal sem efeitos de dados mesmo que a instrução não tenha suporte. O trace registra o fetch. O CLI passa a consumir o resultado do step, sem uma segunda decodificação obrigatória. A antiga expectativa de BX não suportado foi substituída por um opcode SWI ainda não implementado.

CPU e barramento foram separados em `src/cpu.cpp` e `src/core.cpp`. A instrução decodificada mantém operandos e metadados, reutilizáveis por análise estática e pelo futuro lifter. Não há dependência de GUI.

## Conceitos

ARM usa instruções de 32 bits; THUMB usa 16 bits. O bit T do CPSR determina a decodificação. Internamente R15 representa o endereço da instrução atual; nas leituras implementadas do PC o valor visível é PC+8 (ARM) ou PC+4 (THUMB). BX escolhe o conjunto pelo bit 0 do destino e alinha o endereço. Isso não simula o pipeline real ou seus custos.

O barrel shifter transforma o segundo operando antes da ALU. LSL/LSR/ASR/ROR com deslocamentos definidos em registrador usam seus oito bits inferiores. Zero em shift por registrador preserva o carry e o operando; zero imediato em LSR/ASR representa 32, e em ROR representa RRX. A implementação usa operações unsigned para evitar shifts inválidos e overflow indefinido em C++.

Flags: N indica sinal do resultado; Z indica zero; C é carry na soma e ausência de borrow na subtração; V indica overflow com sinal. Operações lógicas usam o carry do shifter e preservam V. TST, TEQ, CMP e CMN atualizam flags sem gravar um registrador. Subtrações usam soma com complemento e carry-in, compartilhando a aritmética de ADC/SBC.

## Validação

A suíte inclui um oráculo independente bit-a-bit para shifts (inclusive quantidades 0, 32, 64, 255 e 256) e cálculo de flags aritméticas com inteiros de 64 bits. Verifica ARM -> THUMB -> ARM, largura dos fetches e branches, multiplicação, condição falsa de opcode não implementado e falhas explícitas. Não substitui testes em hardware real ou comparação diferencial com uma referência independente.

Referência para estudo: GBATEK (https://rust-console.github.io/gbatek-gbaonly/). Nenhum core externo foi utilizado.

## Próxima etapa

1. Completar transferências ARM e THUMB, incluindo stack e block transfers, e casos de PC.
2. Implementar banked registers, CPSR/SPSR, exceções e IRQ.
3. Definir timing de barramento e scheduler, validar com ROMs homebrew originais.
4. Adicionar cobertura observada de ROM, sem tratar bytes não visitados como código morto.

### Resultado desta entrega

- GCC 14.2, Linux: baseline original (6 grupos); versão 0.2 (11 grupos); demo CLI aprovada.
- A versão 0.2 também passou com AddressSanitizer e UndefinedBehaviorSanitizer, usando `ASAN_OPTIONS=detect_leaks=0` porque LeakSanitizer não funciona sob ptrace neste ambiente.
- CMake não estava instalado no ambiente de execução; o caminho alternativo com GCC foi utilizado. CMakeLists atualizado, mas a configuração CMake/CTest ainda precisa ser validada.
- Não foram usados ROMs comerciais, hardware físico nem testes diferenciais externos.
