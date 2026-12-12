import { router } from '@kit.ArkUI';
import { C, TextStyles } from '../common/Theme';
import { AppIcon } from '../common/Icons';
import { Layout } from '../common/Layout';
import { PROTOCOL_VERSION } from '../common/ProtocolVersion';
import { T, Languages } from '../common/I18n';
import { AccountSession } from '../models/Models';
import { Avatar, SectionHeader, ToggleRow, ValueRow } from '../components/Basics';
import { MessageCenterEntry } from '../components/MessageCenterEntry';
import { Store } from '../services/Store';

@Component
export struct MeView {
  @Link isDark: boolean;
  @Link session: AccountSession | null;
  @Prop vpWidth: number = 360;
  @Prop deviceCount: number = 0;
  @Prop appCount: number = 0;
  @Prop themeLabel: string = '跟随系统';
  onLogin: () => void = () => {
  };
  onLogout: () => void = () => {
  };
  onSettings: () => void = () => {
  };
  onAbout: () => void = () => {
  };
  onTheme: () => void = () => {
  };
  onHelp: () => void = () => {
  };

  @StorageLink('haptics') haptics: boolean = true;
  @StorageLink('clipboard') clipboard: boolean = true;
  @StorageLink('audio') audio: boolean = true;
  @StorageLink('fps') fps: number = 60;
  @StorageLink('resolution') resolution: string = '1080p';
  @StorageLink('lang') lang: string = 'zh-Hans';

  private tr(key: string): string {
    return T.tl(key, this.lang);
  }

  private trf(key: string, a: string, b: string = '', c: string = ''): string {
    return T.fl(key, this.lang, a, b, c);
  }

  private displayName(): string {
    if (this.session !== null) {
      return this.session.displayName();
    }
    return this.tr('未登录');
  }

  private emailText(): string {
    if (this.session !== null) {
      return this.session.email.length > 0 ? this.session.email : this.tr('已连接 Osmium 账号');
    }
    return this.tr('登录后同步设备与快捷启动');
  }

  private languageLabel(): string {
    return Languages.all[Languages.indexOf(this.lang)].native;
  }

  private initial(): string {
    if (this.session !== null) {
      return this.session.initial();
    }
    return 'O';
  }

  build() {
    Column() {
      Scroll() {
        Row() {
          Column() {
          Row() {
            Text(this.tr('我的'))
              .fontSize(30)
              .fontWeight(FontWeight.Bold)
              .fontColor(C.text(this.isDark))
              .layoutWeight(1)
            MessageCenterEntry({ isDark: this.isDark })
          }
          .width('100%')
          .padding({ top: 6, bottom: 16 })

          Column() {
            Row({ space: 12 }) {
              Avatar({
                label: this.initial(),
                avatarSize: 56,
                useIcon: true,
                from: C.brandSoft(this.isDark),
                fg: C.brand
              })
              Column({ space: 4 }) {
                Row({ space: 6 }) {
                  Text(this.displayName())
                    .fontSize(TextStyles.title)
                    .fontWeight(FontWeight.Medium)
                    .fontColor(C.text(this.isDark))
                    .maxLines(1)
                    .textOverflow({ overflow: TextOverflow.Ellipsis })
                }
                Text(this.emailText())
                  .fontSize(TextStyles.caption)
                  .fontColor(C.text3(this.isDark))
                  .maxLines(1)
                  .textOverflow({ overflow: TextOverflow.Ellipsis })
              }
              .alignItems(HorizontalAlign.Start)
              .layoutWeight(1)

              if (this.session === null) {
                Text(this.tr('登录'))
                  .fontSize(TextStyles.body2)
                  .fontWeight(FontWeight.Medium)
                  .fontColor(C.brand)
                  .padding({ left: 14, right: 14, top: 7, bottom: 7 })
                  .borderRadius(C.radiusFull)
                  .backgroundColor(C.brandSoft(this.isDark))
                  .hitTestBehavior(HitTestMode.Block)
                  .onClick(() => this.onLogin())
              } else {
                AppIcon({ name: 'chevronRight', iconSize: 16, color: C.text4(this.isDark), strokeWidth: 2 })
              }
            }
            .width('100%')
            .padding({ left: 16, right: 16, top: 18, bottom: 16 })
            .onClick(() => {
              if (this.session === null) {
                this.onLogin();
              } else {
                this.onSettings();
              }
            })

            Divider()
              .strokeWidth(0.5)
              .color(C.line(this.isDark))
              .margin({ left: 16, right: 16 })

            Row() {
              Column({ space: 1 }) {
                Text(this.deviceCount.toString())
                  .fontSize(TextStyles.title)
                  .fontWeight(FontWeight.Medium)
                  .fontColor(C.text(this.isDark))
                Text(this.tr('设备'))
                  .fontSize(TextStyles.tiny)
                  .fontColor(C.text3(this.isDark))
              }
              .alignItems(HorizontalAlign.Start)
              .margin({ right: 36 })

              Column({ space: 1 }) {
                Text(this.appCount.toString())
                  .fontSize(TextStyles.title)
                  .fontWeight(FontWeight.Medium)
                  .fontColor(C.text(this.isDark))
                Text(this.tr('快捷应用'))
                  .fontSize(TextStyles.tiny)
                  .fontColor(C.text3(this.isDark))
              }
              .alignItems(HorizontalAlign.Start)

              Blank()

              if (this.session !== null) {
                Row({ space: 4 }) {
                  AppIcon({ name: 'shutdown', iconSize: 14, color: C.text3(this.isDark), strokeWidth: 1.9 })
                  Text(this.tr('退出'))
                    .fontSize(TextStyles.caption)
                    .fontColor(C.text3(this.isDark))
                }
                .padding({ left: 10, right: 10, top: 6, bottom: 6 })
                .borderRadius(C.radiusFull)
                .backgroundColor(C.fill(this.isDark))
                .hitTestBehavior(HitTestMode.Block)
                .onClick(() => this.onLogout())
              }
            }
            .width('100%')
            .padding({ left: 16, right: 16, top: 12, bottom: 14 })
          }
          .width('100%')
          .borderRadius(16)
          .backgroundColor(C.card(this.isDark))
          .border({ width: 0.5, color: C.line(this.isDark) })

          Row() {
            SectionHeader({ title: '账户', isDark: this.isDark })
          }
          .width('100%')
          .margin({ top: 24 })

          Column() {
            ValueRow({
              icon: 'shield',
              title: '账户与安全',
              value: this.session !== null ? '已保护' : '未登录',
              isDark: this.isDark,
              onTap: () => this.session === null ? this.onLogin() : this.onSettings()
            })
            ValueRow({
              icon: 'cloud',
              title: '设备云同步',
              value: this.session !== null ? '已开启' : '登录后开启',
              isDark: this.isDark,
              showDivider: false,
              onTap: () => this.session === null ? this.onLogin() : this.onSettings()
            })
          }
          .width('100%')
          .borderRadius(16)
          .backgroundColor(C.card(this.isDark))
          .clip(true)

          Row() {
            SectionHeader({ title: '偏好设置', isDark: this.isDark })
          }
          .width('100%')
          .margin({ top: 24 })

          Column() {
            ValueRow({
              icon: 'palette',
              title: '外观与主题',
              value: this.themeLabel,
              isDark: this.isDark,
              onTap: () => this.onTheme()
            })
            ValueRow({
              icon: 'globe',
              title: '语言',
              value: this.languageLabel(),
              isDark: this.isDark,
              onTap: () => router.pushUrl({ url: 'pages/LanguagePage' })
            })
            ValueRow({
              icon: 'video',
              title: '串流与画质',
              value: this.resolution + ' · ' + Math.round(this.fps).toString() + ' FPS',
              isDark: this.isDark,
              onTap: () => this.onSettings()
            })
            ValueRow({
              icon: 'mouse',
              title: '控制与手势',
              value: '屏幕点控',
              isDark: this.isDark,
              onTap: () => this.onSettings()
            })
            ToggleRow({
              icon: 'hand',
              title: '触觉反馈',
              subtitle: '点击与手势操作时轻微振动',
              isOn: this.haptics,
              isDark: this.isDark,
              onToggle: (value: boolean) => {
                this.haptics = value;
                Store.setBool('haptics', value);
              }
            })
            ToggleRow({
              icon: 'copy',
              title: '剪贴板同步',
              subtitle: '在设备之间双向同步文本',
              isOn: this.clipboard,
              isDark: this.isDark,
              onToggle: (value: boolean) => {
                this.clipboard = value;
                Store.setBool('clipboard', value);
              }
            })
            ToggleRow({
              icon: 'volume',
              title: '音频转发',
              subtitle: '将远端系统声音播放到本机',
              isOn: this.audio,
              isDark: this.isDark,
              showDivider: false,
              onToggle: (value: boolean) => {
                this.audio = value;
                Store.setBool('audio', value);
              }
            })
          }
          .width('100%')
          .borderRadius(C.radius)
          .backgroundColor(C.card(this.isDark))
          .clip(true)

          Row() {
            SectionHeader({ title: '更多', isDark: this.isDark })
          }
          .width('100%')
          .margin({ top: 20 })

          Column() {
            ValueRow({
              icon: 'info',
              title: '关于 Osmium',
              value: 'v' + PROTOCOL_VERSION,
              isDark: this.isDark,
              onTap: () => this.onAbout()
            })
            ValueRow({
              icon: 'help',
              title: '帮助与反馈',
              isDark: this.isDark,
              onTap: () => this.onHelp()
            })
            ValueRow({
              icon: 'code',
              title: '开源许可',
              value: 'MIT',
              isDark: this.isDark,
              showDivider: false,
              onTap: () => this.onAbout()
            })
          }
          .width('100%')
          .borderRadius(C.radius)
          .backgroundColor(C.card(this.isDark))
          .clip(true)

          Text('Osmium for HarmonyOS - v' + PROTOCOL_VERSION)
            .fontSize(TextStyles.tiny)
            .fontColor(C.text3(this.isDark))
            .width('100%')
            .textAlign(TextAlign.Center)
            .margin({ top: 24 })

          Column()
            .width('100%')
            .height(118)
          }
          .width('100%')
          .constraintSize({ maxWidth: Layout.formMax(this.vpWidth) })
          .padding({ left: C.pagePadding, right: C.pagePadding })
        }
        .width('100%')
        .justifyContent(FlexAlign.Center)
      }
      .scrollBar(BarState.Off)
      .edgeEffect(EdgeEffect.Spring)
      .align(Alignment.Top)
      .width('100%')
      .layoutWeight(1)
    }
    .width('100%')
    .height('100%')
    .backgroundColor(C.bg(this.isDark))
  }
}
