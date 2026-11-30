# Trabalho Compiladores 26.2

## 1. Scanner Manual (C)

Entre na pasta do scanner:
```bash
cd compilador_cm/scanner_cm
```

Compile e execute passando o arquivo de teste:
```bash
gcc main.c scan.c -o teste_scan
./teste_scan teste_sem_erros.cm
```

Arquivos de teste na pasta:
- `teste_sem_erros.cm`
- `teste_com_erros.cm`
- `teste.cm`

---

## 2. Scanner com Flex

Entre na pasta do Flex:
```bash
cd compilador_cm/scanner_cm/scanner-flex
```

Para compilar (caso altere o `scanner.l`) e executar:
```bash
flex scanner.l
gcc lex.yy.c util.c -o flex_exec -lfl
./flex_exec teste2.cm
```

---

## 3. Parser LL(1)

Entre na pasta do parser:
```bash
cd parte2-ex_01
```

Compile e execute passando o arquivo de teste:
```bash
gcc main.c scan.c parser.c -o main
./main teste1.cm
```

Arquivos de teste na pasta:
- `teste1.cm`
- `teste2.cm`
- `teste3_erro.cm` (teste de erro sintático)




## 4. Parser Yacc / Bison (C-Minus)

Entre na pasta do parser:
```bash
cd "Segunda entrega - Analisador Sintático/parte testada"
```

Compile e execute passando o arquivo de teste:
```bash
bison -d yacc.y
gcc MAIN.C SCAN.C ADAPTA.c yacc.tab.c -o analisador_sintatico
./analisador_sintatico teste.cm
```

Arquivos de teste na pasta:
- `teste.cm`
- `teste2.cm`
- `teste_com_erros.cm`

---

## 5. Compilador final e geração MIPS

Compile o projeto dentro de `compilador_final` com `make`. Execute informando
o arquivo C-; o segundo argumento é opcional e define o destino do assembly:

```bash
./compilador programa.cm
./compilador programa.cm programa_mips.txt
```

Sem o segundo argumento, o compilador cria `saida_mips.txt` no diretório de
execução. O arquivo gerado usa assembly MIPS e pode ser aberto no MARS ou no
QtSPIM. A geração ocorre somente depois das análises sintática e semântica
passarem.

A saída inclui variáveis globais, variáveis locais e vetores; expressões
aritméticas e relacionais; atribuições; chamadas e retornos de funções;
condicionais `if`/`else`; e laços `while`. O gerador usa `$v0` para o valor de
expressões, `$fp` para acessar parâmetros e variáveis locais, e uma convenção
de chamada própria compatível entre as funções geradas. A função de entrada
`main` chama o `main` C- e encerra o simulador com o serviço de saída.

---

