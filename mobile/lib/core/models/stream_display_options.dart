import 'package:osmium_mobile/core/constants/osmium_constants.dart';
import 'package:osmium_mobile/core/models/osmium_settings.dart';

typedef StreamResolution = ({int width, int height});
typedef StreamDisplayOption<T extends Object> = ({
  StreamDisplaySource source,
  T? fixedValue,
});
typedef StreamDisplayOptions<T extends Object> = ({
  List<StreamDisplayOption<T>> choices,
  StreamDisplayOption<T> selected,
});

const _resolutionPresets = <StreamResolution>[
  (width: 1280, height: 720),
  (width: 1920, height: 1080),
  (width: 2560, height: 1440),
  (width: 3440, height: 1440),
  (width: 3840, height: 2160),
  (width: 5120, height: 2880),
  (width: 7680, height: 4320),
];

StreamDisplayOptions<T> _displayOptions<T extends Object>(
  StreamDisplaySource source,
  T current,
  List<T> presets,
) => (
  choices: [
    (source: StreamDisplaySource.host, fixedValue: null),
    (source: StreamDisplaySource.controller, fixedValue: null),
    for (final preset in presets)
      (source: StreamDisplaySource.fixed, fixedValue: preset),
  ],
  selected: (
    source: source,
    fixedValue: source == StreamDisplaySource.fixed ? current : null,
  ),
);

extension StreamDisplaySettings on OsmiumSettings {
  StreamDisplayOptions<StreamResolution> get streamResolutionOptions {
    final current = (width: desiredWidth, height: desiredHeight);
    final valid = current.width > 0 && current.height > 0;
    final presets = {..._resolutionPresets, if (valid) current}.toList()
      ..sort((a, b) => (a.width * a.height).compareTo(b.width * b.height));
    final source = !valid && resolutionSource == StreamDisplaySource.fixed
        ? StreamDisplaySource.host
        : resolutionSource;
    return _displayOptions(source, current, presets);
  }

  StreamDisplayOptions<int> get streamFrameRateOptions => _displayOptions(
    frameRateSource,
    desiredFps,
    ({...OsmiumConstants.fpsPresets, desiredFps}.toList()..sort()),
  );

  OsmiumSettings withStreamResolution(
    StreamDisplayOption<StreamResolution> option,
  ) => copyWith(
    resolutionSource: option.source,
    desiredWidth: option.fixedValue?.width,
    desiredHeight: option.fixedValue?.height,
  );

  OsmiumSettings withStreamFrameRate(StreamDisplayOption<int> option) =>
      copyWith(frameRateSource: option.source, desiredFps: option.fixedValue);
}
