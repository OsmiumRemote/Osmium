/// User-facing strings shared by the touch-key layout feature (#11) and the
/// picture placement controls (#9).
///
/// These were previously inlined in widgets. Keeping them here makes them
/// reusable (rail, editor, picker and overlay all show the same labels) and
/// gives a single place to translate when localization is added.
class OsmiumStrings {
  OsmiumStrings._();

  // Touch layout editor.
  static const String touchLayoutTitle = '触屏键位';
  static const String showButtons = '显示按键';
  static const String gameMode = '右手转向';
  static const String dragLayout = '拖动布局';
  static const String newPreset = '新建方案';
  static const String deletePreset = '删除当前方案';
  static const String emptyPreset = '这个方案还没有按键，点下面的按钮添加。';
  static const String addButton = '添加按键';
  static const String presetName = '方案名称';
  static const String name = '名称';
  static const String cancel = '取消';
  static const String confirm = '确定';
  static const String size = '大小';
  static const String opacity = '透明度';
  static const String defaultPreset = '默认';
  static const String vrchatPreset = 'VRChat';
  static const String copyPreset = '复制当前方案';
  static const String builtInPresetNotice = '内置预设不可删除，可复制一份修改';
  static const String presetNumberPrefix = '方案 ';

  // Config export / import.
  static const String exportConfig = '导出配置';
  static const String importConfig = '导入配置';
  static const String exportDialogTitle = '保存键位配置';
  static const String importDialogTitle = '选择键位配置文件';
  static const String configFileName = 'osmium-touch-layout.json';
  static const String exportSuccess = '配置已导出';
  static const String importSuccess = '配置已导入';
  static const String exportFailed = '导出配置失败';
  static const String importFailed = '导入失败，文件格式不正确';

  // Single button editor.
  static const String editButton = '编辑按键';
  static const String changeBinding = '更换按键';
  static const String horizontalPosition = '水平位置';
  static const String verticalPosition = '垂直位置';
  static const String deleteButton = '删除按键';
  static const String placementHint = '关闭面板后拖动新按键定位，完成后点「应用」';
  static const String apply = '应用';
  static const String editPictureButtons = '编辑画面按键';
  static const String close = '关闭';
  static const String dragToReposition = '在画面上拖动按钮调整位置';

  // Right-finger look tuning.
  static const String lookSpeed = '滑动速度';
  static const String lookSensitivity = '滑动灵敏度';
  static const String sprintShift = '摇杆叠加 Shift';
  static const String stickAsWheel = '摇杆作滚轮';
  static const String tapAsTouch = '触摸模式';
  static const String tapAsMouse = '鼠标模式';
  static const String middleKey = '中键';
  static const String wheelKey = '滚轮';

  // Key picker.
  static const String pickKey = '选择按键';
  static const String singleKey = '单键';
  static const String comboKey = '组合键';
  static const String mouse = '鼠标';
  static const String joystick = '摇杆';
  static const String mouseLeft = '鼠标左键';
  static const String mouseMiddle = '鼠标中键';
  static const String mouseRight = '鼠标右键';
  static const String shortMouseLeft = '左键';
  static const String shortMouseMiddle = '中键';
  static const String shortMouseRight = '右键';
  static const String unbound = '未绑定';

  // Session controls.
  static const String keys = '键位';
  static const String screenRatio = '屏幕比例';
  static const List<String> displayModes = ['自适应', '拉伸', '原始'];
}
