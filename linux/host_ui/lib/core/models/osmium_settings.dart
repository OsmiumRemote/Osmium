/// Minimal Linux-host subset of `mac/lib/core/models/osmium_settings.dart`.
///
/// `aux_channel.dart` (reused verbatim from mac) imports only
/// `FileTransferDirection` from the settings model; this file keeps that
/// dependency surface minimal instead of porting the full 600-line settings
/// graph. Stage 3 (settings unification) may replace it wholesale.
enum FileTransferDirection { bidirectional, controllerToHost, hostToController }
