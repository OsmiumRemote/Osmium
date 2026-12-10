import 'dart:async';
import 'dart:io';

import 'package:flutter/cupertino.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:macos_ui/macos_ui.dart';
import 'package:path_provider/path_provider.dart';

import '../../core/models/account_models.dart';
import '../../services/session/remote_session_controller.dart';
import '../../services/session/standalone_workspace_client.dart';
import '../../state/app_controller.dart';
import '../theme/osmium_mac_theme.dart';
import '../widgets/glass_focus.dart';
import '../widgets/osmium_card.dart';
import '../widgets/osmium_page.dart';

class StandaloneFilePage extends ConsumerStatefulWidget {
  const StandaloneFilePage({super.key, required this.device});

  final AccountDeviceDto device;

  @override
  ConsumerState<StandaloneFilePage> createState() => _StandaloneFilePageState();
}

class _StandaloneFilePageState extends ConsumerState<StandaloneFilePage> {
  late final RemoteSessionController _connection;
  StandaloneWorkspaceClient? _workspace;
  Directory? _local;
  List<WorkspaceEntry> _localEntries = const [];
  WorkspaceEntry? _localSelected;
  String _relative = '';
  RemoteWorkspaceDirectory? _remote;
  WorkspaceEntry? _remoteSelected;
  String? _message;
  bool _busy = false;

  @override
  void initState() {
    super.initState();
    final app = ref.read(appControllerProvider);
    _connection = RemoteSessionController(
      engine: ref.read(osmiumEngineProvider),
      platformBridge: ref.read(platformBridgeProvider),
      signaling: app.signaling,
      initialSettings: app.settings,
      refreshAuthToken: app.refreshLtokenForRemoteConnect,
    )..addListener(_onConnectionChanged);
    WidgetsBinding.instance.addPostFrameCallback((_) {
      if (mounted) unawaited(_run(_start));
    });
  }

  @override
  void dispose() {
    _workspace?.dispose();
    _connection.removeListener(_onConnectionChanged);
    _connection.dispose();
    super.dispose();
  }

  void _onConnectionChanged() {
    if (!mounted) return;
    if (_connection.phase == SessionPhase.ended ||
        _connection.phase == SessionPhase.failed) {
      _workspace?.dispose();
      _workspace = null;
    }
    setState(() {});
  }

  Future<void> _start() async {
    final app = ref.read(appControllerProvider);
    _workspace?.dispose();
    setState(() {
      _workspace = null;
      _remote = null;
      _remoteSelected = null;
      _relative = '';
    });
    final home = Platform.environment['HOME'];
    if (_local == null) {
      await _loadLocal(
        home == null
            ? await getApplicationDocumentsDirectory()
            : Directory(home),
      );
    }
    if (!mounted) return;
    final token =
        await app.refreshLtokenForRemoteConnect() ??
        app.accountService.currentLtoken;
    if (!mounted) return;
    await _connection.connect(
      SessionConnectRequest(
        targetDeviceId: widget.device.deviceId,
        targetDeviceName: widget.device.displayName,
        sameAccount: true,
        fileTransferOnly: true,
      ),
      ltoken: token,
    );
    if (!mounted) return;
    final channel = _connection.standaloneWorkspace;
    if (_connection.phase != SessionPhase.streaming || channel == null) return;
    _workspace = StandaloneWorkspaceClient(channel);
    await _loadRemote('');
  }

  Future<void> _run(Future<void> Function() action) async {
    if (_busy) return;
    setState(() {
      _busy = true;
      _message = null;
    });
    try {
      await action();
    } on FileSystemException catch (error) {
      if (mounted) setState(() => _message = error.message);
    } on TimeoutException {
      if (mounted) setState(() => _message = '等待文件操作超时');
    } finally {
      if (mounted) setState(() => _busy = false);
    }
  }

  Future<void> _loadLocal(Directory directory) async {
    final root = Directory(await directory.resolveSymbolicLinks());
    final entries = <WorkspaceEntry>[];
    await for (final item in root.list(followLinks: false)) {
      if (item is! File && item is! Directory) continue;
      final name = item.uri.pathSegments.lastWhere(
        (segment) => segment.isNotEmpty,
      );
      if (workspaceEntryName(name)) {
        entries.add((name: name, directory: item is Directory, size: 0));
      }
    }
    entries.sort(
      (a, b) => a.directory == b.directory
          ? a.name.toLowerCase().compareTo(b.name.toLowerCase())
          : a.directory
          ? -1
          : 1,
    );
    if (mounted) {
      setState(() {
        _local = root;
        _localEntries = entries;
        _localSelected = null;
      });
    }
  }

  Future<void> _loadRemote(String relative) async {
    final client = _workspace;
    if (client == null) return;
    final listing = await client.list(relative);
    if (mounted && identical(client, _workspace)) {
      setState(() {
        _relative = relative;
        _remote = listing;
        _remoteSelected = null;
      });
    }
  }

  String _remotePath(String name) =>
      _relative.isEmpty ? name : '$_relative/$name';

  Future<void> _upload() async {
    final local = _local;
    final selected = _localSelected;
    final workspace = _workspace;
    if (workspace == null || local == null || selected == null) return;
    await workspace.upload(
      File('${local.path}/${selected.name}'),
      _remotePath(selected.name),
    );
    if (!mounted) return;
    setState(() => _message = '上传完成');
    await _loadRemote(_relative);
  }

  Future<void> _download() async {
    final local = _local;
    final selected = _remoteSelected;
    final workspace = _workspace;
    if (workspace == null || local == null || selected == null) return;
    final target = File('${local.path}/${selected.name}');
    if (await FileSystemEntity.type(target.path, followLinks: false) !=
        FileSystemEntityType.notFound) {
      throw const FileSystemException('本机已有同名文件，请先选择其它目录。');
    }
    await workspace.download(_remotePath(selected.name), selected.size, target);
    if (!mounted) return;
    setState(() => _message = '下载完成');
    await _loadLocal(local);
  }

  void _activate(WorkspaceEntry item, {required bool remote}) {
    if (_busy) return;
    if (item.directory) {
      unawaited(
        _run(
          () => remote
              ? _loadRemote(_remotePath(item.name))
              : _loadLocal(Directory('${_local!.path}/${item.name}')),
        ),
      );
    } else {
      setState(() {
        if (remote) {
          _remoteSelected = item;
        } else {
          _localSelected = item;
        }
      });
    }
  }

  @override
  Widget build(BuildContext context) {
    final connected = _workspace != null;
    final canRetry =
        _connection.phase == SessionPhase.failed ||
        _connection.phase == SessionPhase.ended ||
        _connection.phase == SessionPhase.idle;
    final remote = _remote;
    final local = _local;
    return OsmiumPage(
      title: '文件传输 · ${widget.device.displayName}',
      leading: MacosBackButton(onPressed: () => Navigator.of(context).pop()),
      body: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          spacing: 12,
          crossAxisAlignment: CrossAxisAlignment.stretch,
          children: [
            Row(
              spacing: 12,
              children: [
                if (_busy) const ProgressCircle(radius: 8),
                Expanded(
                  child: Text(_message ?? _connection.statusText, maxLines: 2),
                ),
                if (!_busy && !connected && canRetry)
                  OsmiumButton(
                    onPressed: () => _run(_start),
                    child: const Text('重试'),
                  ),
              ],
            ),
            Expanded(
              child: Row(
                crossAxisAlignment: CrossAxisAlignment.stretch,
                spacing: 12,
                children: [
                  Expanded(
                    child: _FilePane(
                      title: '本机',
                      path: local?.path,
                      entries: _localEntries,
                      selected: _localSelected,
                      onOpen: (entry) => _activate(entry, remote: false),
                      onUp:
                          !_busy &&
                              local != null &&
                              local.path != local.parent.path
                          ? () => _run(() => _loadLocal(local.parent))
                          : null,
                      transferLabel: '上传',
                      transfer:
                          !_busy &&
                              connected &&
                              remote?.canUpload == true &&
                              _localSelected != null
                          ? () => _run(_upload)
                          : null,
                    ),
                  ),
                  Expanded(
                    child: _FilePane(
                      title: widget.device.displayName,
                      path: remote?.path,
                      entries: remote?.entries ?? const [],
                      selected: _remoteSelected,
                      onOpen: (entry) => _activate(entry, remote: true),
                      onUp: !_busy && connected && _relative.isNotEmpty
                          ? () => _run(
                              () => _loadRemote(
                                _relative.contains('/')
                                    ? _relative.substring(
                                        0,
                                        _relative.lastIndexOf('/'),
                                      )
                                    : '',
                              ),
                            )
                          : null,
                      transferLabel: '下载',
                      transfer:
                          !_busy &&
                              connected &&
                              remote?.canDownload == true &&
                              local != null &&
                              _remoteSelected != null
                          ? () => _run(_download)
                          : null,
                    ),
                  ),
                ],
              ),
            ),
          ],
        ),
      ),
    );
  }
}

class _FilePane extends StatelessWidget {
  const _FilePane({
    required this.title,
    required this.path,
    required this.entries,
    required this.selected,
    required this.onOpen,
    required this.onUp,
    required this.transferLabel,
    required this.transfer,
  });

  final String title;
  final String? path;
  final List<WorkspaceEntry> entries;
  final WorkspaceEntry? selected;
  final ValueChanged<WorkspaceEntry> onOpen;
  final VoidCallback? onUp;
  final String transferLabel;
  final VoidCallback? transfer;

  @override
  Widget build(BuildContext context) => OsmiumCard(
    child: Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      spacing: 8,
      children: [
        Row(
          spacing: 6,
          children: [
            Expanded(
              child: Text(title, maxLines: 1, overflow: TextOverflow.ellipsis),
            ),
            MacosIconButton(
              icon: const Icon(CupertinoIcons.arrow_up, size: 16),
              onPressed: onUp,
            ),
            OsmiumButton(onPressed: transfer, child: Text(transferLabel)),
          ],
        ),
        if (path != null)
          Text(
            path!,
            maxLines: 1,
            overflow: TextOverflow.ellipsis,
            style: TextStyle(
              color: OsmiumMacTheme.secondaryText(context),
              fontSize: 12,
            ),
          ),
        Expanded(
          child: ListView.builder(
            itemCount: entries.length,
            itemBuilder: (context, index) {
              final entry = entries[index];
              return Semantics(
                button: true,
                selected: entry == selected,
                child: GlassFocus(
                  onActivate: () => onOpen(entry),
                  child: GestureDetector(
                    behavior: HitTestBehavior.opaque,
                    onTap: () => onOpen(entry),
                    child: ColoredBox(
                      color: entry == selected
                          ? OsmiumMacTheme.brand(context)
                                .withValues(alpha: 0.18)
                          : const Color(0x00000000),
                      child: Padding(
                        padding: const EdgeInsets.symmetric(
                          horizontal: 6,
                          vertical: 6,
                        ),
                        child: Row(
                          spacing: 6,
                          children: [
                            Icon(
                              entry.directory
                                  ? CupertinoIcons.folder
                                  : CupertinoIcons.doc,
                              size: 16,
                            ),
                            Expanded(
                              child: Text(
                                entry.name,
                                maxLines: 1,
                                overflow: TextOverflow.ellipsis,
                              ),
                            ),
                            if (entry.directory)
                              const Icon(
                                CupertinoIcons.chevron_right,
                                size: 12,
                              ),
                          ],
                        ),
                      ),
                    ),
                  ),
                ),
              );
            },
          ),
        ),
      ],
    ),
  );
}
