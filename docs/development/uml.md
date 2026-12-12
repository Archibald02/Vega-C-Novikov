# Архитектура Quant Price Live

## Компоненты

```mermaid
flowchart TD
    API["MOEX ISS"] --> I["Qt Network и разбор JSON"]
    I --> G["Qt Widgets • live_widgets"]
    D["Синтетическое ДЕМО"] --> G
    G -->|Bar и SimConfig| N["Библиотека quant • C++17"]
    C["quant_holdout • файл или stdin"] -->|Bar и SimConfig| N
    N --> R["Результаты симуляции"]
    R --> H["Qt • графики, PDF, снимок"]
    R --> O["CLI • таблица stdout"]
```

## Классы движка

```mermaid
classDiagram
    ResearchPanel ..> SimConfig : settings
    ResearchPanel ..> PaperEngine : проигрывание
    PaperEngine *-- CandleFeatures
    PaperEngine *-- SimConfig
    SimConfig *-- Strategy
    Strategy *-- RuleGroup
    RuleGroup *-- Rule
    PaperEngine *-- SimResult
    SimResult *-- Metrics
    SimResult *-- ExecutionTrace
    class PaperEngine {
        +warmup(Bar)
        +step(Bar)
        +request_stop(reason)
        +finish()
        +result() SimResult
    }
    class CandleFeatures {
        +push(Bar) Features
    }
```

## Последовательность проверки

```mermaid
sequenceDiagram
    actor User as Пользователь
    participant UI as ResearchPanel
    participant Task as Рабочий поток
    participant Core as Ядро quant
    User->>UI: Рассчитать
    UI->>Task: Закрытые свечи и копия настроек
    loop По свечам в порядке времени
        Task->>Core: Следующий Bar
        Core->>Core: Исполнение ожидающего сигнала, риск, новое решение
    end
    alt Отмена или смена параметров
        UI->>Task: Флаг отмены
        Task-->>UI: Результат исключён из публикации
    else Готово
        Task-->>UI: LabResult
        UI-->>User: Капитал, просадка и журнал
    end
```

[Интерфейсы ядра](../../include/quant) · [Ограничения модели](pipeline.md) · [Матрица требований](requirements.md)
