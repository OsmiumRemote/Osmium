import 'dart:io';

typedef WorkspaceVolume = ({String label, String path});

// Keep at most one bounded directory per pane or authenticated host session.
const workspaceEntryLimit = 24000;

String workspaceVolumeLabel(String path) =>
    path == '/' ? '/' : path.split('/').last;

bool linuxVirtualWorkspacePath(String path) =>
    const [
      '/proc',
      '/sys',
      '/dev',
    ].any((root) => path == root || path.startsWith('$root/')) ||
    ((path == '/run' || path.startsWith('/run/')) &&
        !path.startsWith('/run/media/'));

/// Physical and user-mounted volumes, excluding kernel and service mounts.
/// Local filesystem checks still determine whether each entry can be used.
Future<List<WorkspaceVolume>> linuxWorkspaceVolumes() async {
  try {
    return parseLinuxWorkspaceVolumes(
      await File('/proc/self/mountinfo').readAsLines(),
    );
  } on FileSystemException {
    return const [(label: '/', path: '/')];
  }
}

List<WorkspaceVolume> parseLinuxWorkspaceVolumes(Iterable<String> lines) {
  final paths = <String>{'/'};
  final escaped = RegExp(r'\\([0-7]{3})');
  for (final line in lines) {
    final halves = line.split(' - ');
    if (halves.length != 2) continue;
    final left = halves.first.split(' ');
    final right = halves.last.split(' ');
    if (left.length < 5 || right.length < 2) continue;
    if (!right[1].startsWith('/dev/') && right.first != 'zfs') continue;
    final path = left[4].replaceAllMapped(
      escaped,
      (match) => String.fromCharCode(int.parse(match[1]!, radix: 8)),
    );
    if (path.startsWith('/') && !linuxVirtualWorkspacePath(path)) {
      paths.add(path);
    }
  }
  return [
    for (final path in paths) (label: workspaceVolumeLabel(path), path: path),
  ];
}
