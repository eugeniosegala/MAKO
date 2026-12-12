/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "i18n.hpp"

#include <array>

using namespace mako::cli::i18n;

namespace {
    constexpr Strings english{
        .validation_success = "Validation success",
        .validation_missing_file = "Validation failed: configuration file does not exist",
        .validation_failed = "Validation failed: ",
        .benchmark_results = "benchmark results (ran for ",
        .benchmark_iterations = "  iterations:       ",
        .benchmark_generated_frames = "  generated frames: ",
        .benchmark_total_frames = "  total frames:     ",
        .benchmark_generated_fps = "  fps (generated):  ",
        .benchmark_total_fps = "  fps (total):      ",
        .benchmark_seconds = " seconds):\n",
        .error = "error: ",
        .flow_scale_range = "flow scale must be between 0.25 and 1.0",
        .multiplier_minimum = "multiplier must be 2 or greater",
        .dimensions_positive = "width and height must be positive integers",
        .duration_positive = "duration must be a positive integer",
        .gpu_not_found = "failed to find specified GPU: ",
        .debug_path_missing = "debug path does not exist: ",
        .debug_filename_invalid = "invalid debug file name: ",
        .frame_wait_failed = "failed to wait for frame",
        .debug_image_open_failed = "failed to open debug image",
        .debug_image_read_failed = "failed to read debug image",
    };

    constexpr Strings portuguese_brazil{
        .validation_success = "Validação concluída com sucesso",
        .validation_missing_file = "Falha na validação: arquivo de configuração não existe",
        .validation_failed = "Falha na validação: ",
        .benchmark_results = "resultados do benchmark (executado por ",
        .benchmark_iterations = "  iterações:        ",
        .benchmark_generated_frames = "  quadros gerados:  ",
        .benchmark_total_frames = "  quadros totais:   ",
        .benchmark_generated_fps = "  fps (gerados):    ",
        .benchmark_total_fps = "  fps (total):      ",
        .benchmark_seconds = " segundos):\n",
        .error = "erro: ",
        .flow_scale_range = "a escala de fluxo deve estar entre 0.25 e 1.0",
        .multiplier_minimum = "o multiplicador deve ser 2 ou maior",
        .dimensions_positive = "largura e altura devem ser números inteiros positivos",
        .duration_positive = "a duração deve ser um número inteiro positivo",
        .gpu_not_found = "falha ao encontrar a GPU especificada: ",
        .debug_path_missing = "caminho de depuração não existe: ",
        .debug_filename_invalid = "nome de arquivo de depuração inválido: ",
        .frame_wait_failed = "falha ao aguardar o quadro",
        .debug_image_open_failed = "falha ao abrir a imagem de depuração",
        .debug_image_read_failed = "falha ao ler a imagem de depuração",
    };

    constexpr Strings portuguese_portugal{
        .validation_success = "Validação concluída com sucesso",
        .validation_missing_file = "Falha na validação: ficheiro de configuração não existe",
        .validation_failed = "Falha na validação: ",
        .benchmark_results = "resultados do benchmark (executado durante ",
        .benchmark_iterations = "  iterações:        ",
        .benchmark_generated_frames = "  fotogramas gerados: ",
        .benchmark_total_frames = "  fotogramas totais:  ",
        .benchmark_generated_fps = "  fps (gerados):      ",
        .benchmark_total_fps = "  fps (total):        ",
        .benchmark_seconds = " segundos):\n",
        .error = "erro: ",
        .flow_scale_range = "a escala de fluxo deve estar entre 0.25 e 1.0",
        .multiplier_minimum = "o multiplicador deve ser 2 ou superior",
        .dimensions_positive = "a largura e a altura devem ser números inteiros positivos",
        .duration_positive = "a duração deve ser um número inteiro positivo",
        .gpu_not_found = "falha ao encontrar a GPU especificada: ",
        .debug_path_missing = "o caminho de depuração não existe: ",
        .debug_filename_invalid = "nome de ficheiro de depuração inválido: ",
        .frame_wait_failed = "falha ao aguardar o fotograma",
        .debug_image_open_failed = "falha ao abrir a imagem de depuração",
        .debug_image_read_failed = "falha ao ler a imagem de depuração",
    };

    constexpr Strings spanish{
        .validation_success = "Validación completada correctamente",
        .validation_missing_file = "Falló la validación: el archivo de configuración no existe",
        .validation_failed = "Falló la validación: ",
        .benchmark_results = "resultados del benchmark (ejecutado durante ",
        .benchmark_iterations = "  iteraciones:        ",
        .benchmark_generated_frames = "  fotogramas generados: ",
        .benchmark_total_frames = "  fotogramas totales:  ",
        .benchmark_generated_fps = "  fps (generados):     ",
        .benchmark_total_fps = "  fps (total):         ",
        .benchmark_seconds = " segundos):\n",
        .error = "error: ",
        .flow_scale_range = "la escala de flujo debe estar entre 0.25 y 1.0",
        .multiplier_minimum = "el multiplicador debe ser 2 o mayor",
        .dimensions_positive = "el ancho y el alto deben ser números enteros positivos",
        .duration_positive = "la duración debe ser un número entero positivo",
        .gpu_not_found = "no se pudo encontrar la GPU especificada: ",
        .debug_path_missing = "la ruta de depuración no existe: ",
        .debug_filename_invalid = "nombre de archivo de depuración no válido: ",
        .frame_wait_failed = "falló la espera del fotograma",
        .debug_image_open_failed = "no se pudo abrir la imagen de depuración",
        .debug_image_read_failed = "no se pudo leer la imagen de depuración",
    };

    constexpr Strings chinese_taiwan{
        .validation_success = "驗證成功",
        .validation_missing_file = "驗證失敗：找不到設定檔",
        .validation_failed = "驗證失敗：",
        .benchmark_results = "效能測試結果（執行時間：",
        .benchmark_iterations = "  迭代次數：      ",
        .benchmark_generated_frames = "  生成影格數：    ",
        .benchmark_total_frames = "  總影格數：      ",
        .benchmark_generated_fps = "  生成影格 FPS：  ",
        .benchmark_total_fps = "  總 FPS：        ",
        .benchmark_seconds = " 秒）\n",
        .error = "錯誤：",
        .flow_scale_range = "光流縮放必須介於 0.25 與 1.0 之間",
        .multiplier_minimum = "倍率至少為 2",
        .dimensions_positive = "寬度與高度必須是正整數",
        .duration_positive = "執行時間必須是正整數",
        .gpu_not_found = "找不到指定的 GPU：",
        .debug_path_missing = "找不到偵錯路徑：",
        .debug_filename_invalid = "偵錯檔案名稱無效：",
        .frame_wait_failed = "等待影格時發生錯誤",
        .debug_image_open_failed = "無法開啟偵錯影像",
        .debug_image_read_failed = "無法讀取偵錯影像",
    };

    constexpr Strings korean{
        .validation_success = "검증에 성공했습니다",
        .validation_missing_file = "검증 실패: 설정 파일을 찾을 수 없습니다",
        .validation_failed = "검증 실패: ",
        .benchmark_results = "벤치마크 결과 (실행 시간: ",
        .benchmark_iterations = "  반복 횟수:        ",
        .benchmark_generated_frames = "  생성된 프레임 수: ",
        .benchmark_total_frames = "  전체 프레임 수:   ",
        .benchmark_generated_fps = "  생성 프레임 FPS:  ",
        .benchmark_total_fps = "  전체 FPS:         ",
        .benchmark_seconds = "초):\n",
        .error = "오류: ",
        .flow_scale_range = "흐름 배율은 0.25 이상 1.0 이하여야 합니다",
        .multiplier_minimum = "배율은 2 이상이어야 합니다",
        .dimensions_positive = "너비와 높이는 양의 정수여야 합니다",
        .duration_positive = "실행 시간은 양의 정수여야 합니다",
        .gpu_not_found = "지정한 GPU를 찾을 수 없습니다: ",
        .debug_path_missing = "디버그 경로를 찾을 수 없습니다: ",
        .debug_filename_invalid = "디버그 파일 이름이 잘못되었습니다: ",
        .frame_wait_failed = "프레임 대기에 실패했습니다",
        .debug_image_open_failed = "디버그 이미지를 열 수 없습니다",
        .debug_image_read_failed = "디버그 이미지를 읽을 수 없습니다",
    };

    constexpr Strings japanese{
        .validation_success = "検証に成功しました",
        .validation_missing_file = "検証失敗：設定ファイルが見つかりません",
        .validation_failed = "検証失敗：",
        .benchmark_results = "ベンチマーク結果（実行時間：",
        .benchmark_iterations = "  反復回数：           ",
        .benchmark_generated_frames = "  生成フレーム数：     ",
        .benchmark_total_frames = "  総フレーム数：       ",
        .benchmark_generated_fps = "  生成フレームの FPS： ",
        .benchmark_total_fps = "  合計 FPS：           ",
        .benchmark_seconds = " 秒）\n",
        .error = "エラー：",
        .flow_scale_range = "フロースケールは 0.25 以上 1.0 以下で指定してください",
        .multiplier_minimum = "倍率には 2 以上の値を指定してください",
        .dimensions_positive = "幅と高さには正の整数を指定してください",
        .duration_positive = "実行時間には正の整数を指定してください",
        .gpu_not_found = "指定した GPU が見つかりません：",
        .debug_path_missing = "デバッグ用のパスが見つかりません：",
        .debug_filename_invalid = "デバッグ用のファイル名が無効です：",
        .frame_wait_failed = "フレームの待機に失敗しました",
        .debug_image_open_failed = "デバッグ画像を開けませんでした",
        .debug_image_read_failed = "デバッグ画像を読み込めませんでした",
    };

    constexpr Strings ukrainian{
        .validation_success = "Перевірку пройдено",
        .validation_missing_file = "Помилка перевірки: файл конфігурації не знайдено",
        .validation_failed = "Помилка перевірки: ",
        .benchmark_results = "Результати тесту продуктивності (тривалість: ",
        .benchmark_iterations = "  Кількість ітерацій:      ",
        .benchmark_generated_frames = "  Згенеровано кадрів:      ",
        .benchmark_total_frames = "  Усього кадрів:           ",
        .benchmark_generated_fps = "  FPS згенерованих кадрів: ",
        .benchmark_total_fps = "  Загальний FPS:           ",
        .benchmark_seconds = " с):\n",
        .error = "Помилка: ",
        .flow_scale_range = "Масштаб оптичного потоку має бути в межах від 0.25 до 1.0",
        .multiplier_minimum = "Множник має бути не меншим за 2",
        .dimensions_positive = "Ширина та висота мають бути додатними цілими числами",
        .duration_positive = "Тривалість має бути додатним цілим числом",
        .gpu_not_found = "Не вдалося знайти вказаний GPU: ",
        .debug_path_missing = "Шлях для налагодження не існує: ",
        .debug_filename_invalid = "Некоректна назва файлу налагодження: ",
        .frame_wait_failed = "Не вдалося дочекатися кадру",
        .debug_image_open_failed = "Не вдалося відкрити зображення для налагодження",
        .debug_image_read_failed = "Не вдалося прочитати зображення для налагодження",
    };

    constexpr Strings chinese_simplified{
        .validation_success = "验证成功",
        .validation_missing_file = "验证失败：找不到配置文件",
        .validation_failed = "验证失败：",
        .benchmark_results = "性能测试结果（运行时间：",
        .benchmark_iterations = "  迭代次数：   ",
        .benchmark_generated_frames = "  生成帧数：   ",
        .benchmark_total_frames = "  总帧数：     ",
        .benchmark_generated_fps = "  生成帧 FPS： ",
        .benchmark_total_fps = "  总 FPS：     ",
        .benchmark_seconds = " 秒）\n",
        .error = "错误：",
        .flow_scale_range = "光流缩放必须在 0.25 到 1.0 之间",
        .multiplier_minimum = "倍率必须大于或等于 2",
        .dimensions_positive = "宽度和高度必须为正整数",
        .duration_positive = "运行时间必须为正整数",
        .gpu_not_found = "找不到指定的 GPU：",
        .debug_path_missing = "找不到调试路径：",
        .debug_filename_invalid = "调试文件名无效：",
        .frame_wait_failed = "等待帧时出错",
        .debug_image_open_failed = "无法打开调试图像",
        .debug_image_read_failed = "无法读取调试图像",
    };

    constexpr Strings german{
        .validation_success = "Validierung erfolgreich",
        .validation_missing_file = "Validierung fehlgeschlagen: Konfigurationsdatei nicht gefunden",
        .validation_failed = "Validierung fehlgeschlagen: ",
        .benchmark_results = "Benchmark-Ergebnisse (Laufzeit: ",
        .benchmark_iterations = "  Durchläufe:        ",
        .benchmark_generated_frames = "  Generierte Bilder: ",
        .benchmark_total_frames = "  Bilder insgesamt:  ",
        .benchmark_generated_fps = "  FPS (generiert):   ",
        .benchmark_total_fps = "  FPS (gesamt):      ",
        .benchmark_seconds = " s):\n",
        .error = "Fehler: ",
        .flow_scale_range = "Die Bewegungsschätzungsskala muss zwischen 0.25 und 1.0 liegen",
        .multiplier_minimum = "Der Multiplikator muss mindestens 2 betragen",
        .dimensions_positive = "Breite und Höhe müssen positive ganze Zahlen sein",
        .duration_positive = "Die Laufzeit muss eine positive ganze Zahl sein",
        .gpu_not_found = "Die angegebene GPU wurde nicht gefunden: ",
        .debug_path_missing = "Der Debug-Pfad existiert nicht: ",
        .debug_filename_invalid = "Ungültiger Debug-Dateiname: ",
        .frame_wait_failed = "Warten auf das Bild fehlgeschlagen",
        .debug_image_open_failed = "Das Debug-Bild konnte nicht geöffnet werden",
        .debug_image_read_failed = "Das Debug-Bild konnte nicht gelesen werden",
    };

    constexpr Strings russian{
        .validation_success = "Проверка пройдена",
        .validation_missing_file = "Ошибка проверки: файл конфигурации не найден",
        .validation_failed = "Ошибка проверки: ",
        .benchmark_results = "Результаты теста производительности (время: ",
        .benchmark_iterations = "  Число итераций:             ",
        .benchmark_generated_frames = "  Сгенерировано кадров:       ",
        .benchmark_total_frames = "  Всего кадров:               ",
        .benchmark_generated_fps = "  FPS сгенерированных кадров: ",
        .benchmark_total_fps = "  Общий FPS:                  ",
        .benchmark_seconds = " с):\n",
        .error = "Ошибка: ",
        .flow_scale_range = "Масштаб оптического потока должен быть в диапазоне от 0.25 до 1.0",
        .multiplier_minimum = "Множитель должен быть не меньше 2",
        .dimensions_positive = "Ширина и высота должны быть положительными целыми числами",
        .duration_positive = "Время выполнения должно быть положительным целым числом",
        .gpu_not_found = "Не удалось найти указанный GPU: ",
        .debug_path_missing = "Путь для отладки не существует: ",
        .debug_filename_invalid = "Недопустимое имя файла отладки: ",
        .frame_wait_failed = "Не удалось дождаться кадра",
        .debug_image_open_failed = "Не удалось открыть изображение для отладки",
        .debug_image_read_failed = "Не удалось прочитать изображение для отладки",
    };

    constexpr Strings turkish{
        .validation_success = "Doğrulama başarılı",
        .validation_missing_file = "Doğrulama başarısız: yapılandırma dosyası bulunamadı",
        .validation_failed = "Doğrulama başarısız: ",
        .benchmark_results = "Performans testi sonuçları (süre: ",
        .benchmark_iterations = "  Yineleme sayısı:     ",
        .benchmark_generated_frames = "  Oluşturulan kareler: ",
        .benchmark_total_frames = "  Toplam kare sayısı:  ",
        .benchmark_generated_fps = "  Oluşturulan FPS:     ",
        .benchmark_total_fps = "  Toplam FPS:          ",
        .benchmark_seconds = " saniye):\n",
        .error = "Hata: ",
        .flow_scale_range = "Akış ölçeği 0.25 ile 1.0 arasında olmalıdır",
        .multiplier_minimum = "Çarpan en az 2 olmalıdır",
        .dimensions_positive = "Genişlik ve yükseklik pozitif tam sayılar olmalıdır",
        .duration_positive = "Süre pozitif bir tam sayı olmalıdır",
        .gpu_not_found = "Belirtilen GPU bulunamadı: ",
        .debug_path_missing = "Hata ayıklama yolu bulunamadı: ",
        .debug_filename_invalid = "Geçersiz hata ayıklama dosyası adı: ",
        .frame_wait_failed = "Kare beklenirken hata oluştu",
        .debug_image_open_failed = "Hata ayıklama görüntüsü açılamadı",
        .debug_image_read_failed = "Hata ayıklama görüntüsü okunamadı",
    };

    constexpr std::array catalogs{
        Catalog{Language::English, "en", english},
        Catalog{Language::PortugueseBrazil, "pt-BR", portuguese_brazil},
        Catalog{Language::PortuguesePortugal, "pt-PT", portuguese_portugal},
        Catalog{Language::Spanish, "es", spanish},
        Catalog{Language::Korean, "ko", korean},
        Catalog{Language::Japanese, "ja", japanese},
        Catalog{Language::Ukrainian, "uk", ukrainian},
        Catalog{Language::ChineseSimplified, "zh", chinese_simplified},
        Catalog{Language::ChineseTaiwan, "zh-TW", chinese_taiwan},
        Catalog{Language::German, "de", german},
        Catalog{Language::Russian, "ru", russian},
        Catalog{Language::Turkish, "tr", turkish},
    };
}

std::span<const Catalog> mako::cli::i18n::supported_languages() noexcept {
    return catalogs;
}

std::string mako::cli::i18n::language_choices() {
    std::string choices;
    for (const auto& catalog : catalogs) {
        if (!choices.empty())
            choices += ", ";
        choices += catalog.code;
    }
    return choices;
}

const Strings& mako::cli::i18n::strings(const Language language) noexcept {
    for (const auto& catalog : catalogs) {
        if (catalog.language == language)
            return catalog.messages;
    }
    return english;
}

std::optional<Language> mako::cli::i18n::language_from_code(
        const std::string_view code_value) noexcept {
    for (const auto& catalog : catalogs) {
        if (catalog.code == code_value)
            return catalog.language;
    }
    return std::nullopt;
}
