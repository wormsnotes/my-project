# Материалы независимого ревью

Эти небольшие примеры сопровождают [отчёт](../CODE_REVIEW.md) от 8 декабря
2026 года. Они сохранены вместе с ним для проверки замечаний; исходные рабочие
отчёты и сборки остаются в `build/review/` и не входят в Git.

- `flat.csv` и `flat-backtest.csv`: постоянные дробные цены и неверное покрытие
  вырожденного интервала в `fx-only`.
- `huge.csv` и `huge-cli.txt`: конечная ошибка прогноза при бесконечном RMSE.
- `probes.cpp` и `probes.txt`: дополнительные проверки через C++ API и их
  сохранённый вывод. Это диагностический пример, не часть набора GoogleTest.

Воспроизведение из корня проекта после обычной сборки в Ubuntu/WSL:

```bash
mkdir -p build/review
./build/portfolio-risk --stock A=3 --stock-mode fx-only \
  --history-in docs/review/flat.csv --train-end 2024-01-03 \
  --samples 100 --seed 42 --backtest-out build/review/flat-backtest.csv

./build/portfolio-risk --rub 1e200 \
  --history-in docs/review/huge.csv --train-end 2024-01-03 \
  --samples 10 --seed 42 --backtest-out build/review/huge-backtest.csv

c++ -std=c++17 -Iinclude docs/review/probes.cpp build/libportfolio_core.a \
  $(pkg-config --cflags --libs quantlib) -o build/review/probes
./build/review/probes
```

Числа в приложенных файлах относятся к проверенной версии из отчёта. После
исправлений поведение может измениться; прежние результаты сохраняют смысл
как свидетельства обнаруженных случаев.
