import { promptAction, router } from '@kit.ArkUI';
import { C, TextStyles } from '../common/Theme';
import { AppIcon } from '../common/Icons';
import { Layout } from '../common/Layout';
import { T } from '../common/I18n';
import { Device, SessionParams } from '../models/Models';
import { Store } from '../services/Store';
import { DeviceIdentity } from '../services/DeviceIdentity';
import { GradientButton, IconButton } from '../components/Basics';

@Entry
@Component
struct AddDevicePage {
  @StorageLink('isDark') isDark: boolean = false;
  @StorageLink('lang') lang: string = 'zh-Hans';

  private tr(key: string): string {
    return T.tl(key, this.lang);
  }

  private trf(key: string, a: string, b: string = '', c: string = ''): string {
    return T.fl(key, this.lang, a, b, c);
  }
  @State code: string = '';
  @State name: string = '';
  @State pageWidth: number = 360;
  private devices: Device[] = Store.loadDevices();

  private pretty(raw: string): string {
    const digits = DeviceIdentity.normalize(raw);
    let out = '';
    for (let i = 0; i < digits.length; i++) {
      if (i === 3 || i === 6) {
        out += ' ';
      }
      out += digits.charAt(i);
    }
    return out;
  }

  private connectionLabel(): string {
    if (!this.ready()) return this.tr('输入 9 位设备码');
    const hint = DeviceIdentity.findOnlineDevice(this.devices, this.code)?.connectionHint();
    return hint ? this.tr(hint) : this.tr('连接并添加');
  }

  private ready(): boolean {
    return this.code.length === 9;
  }

  private submit(): void {
    if (!this.ready()) {
      promptAction.showToast({ message: this.tr('请输入 9 位设备码') });
      return;
    }
    const known = DeviceIdentity.findOnlineDevice(this.devices, this.code);
    if (known?.allowRemote === false) return;
    const params = new SessionParams();
    params.viewOnly = known?.allowInput === false;
    params.deviceId = this.code;
    params.deviceName = this.name.trim().length > 0 ? this.name.trim() : this.tr('远程设备');
    params.accessCode = '';
    params.sameAccount = true;
    router.replaceUrl({ url: 'pages/SessionPage', params: params });
  }

  @Builder
  step(index: string, title: string, subtitle: string, active: boolean) {
    Column({ space: 6 }) {
      Stack() {
        Text(index)
          .fontSize(12)
          .fontWeight(FontWeight.Medium)
          .fontColor(active ? C.brand : C.text3(this.isDark))
      }
      .width(26)
      .height(26)
      .borderRadius(13)
      .backgroundColor(active ? C.brandSoft(this.isDark) : C.fill(this.isDark))

      Text(this.tr(title))
        .fontSize(12)
        .fontWeight(FontWeight.Medium)
        .fontColor(C.text(this.isDark))
      Text(this.tr(subtitle))
        .fontSize(10)
        .fontColor(C.text3(this.isDark))
        .textAlign(TextAlign.Center)
        .maxLines(2)
    }
    .layoutWeight(1)
  }

  build() {
    Column() {
      Row() {
        IconButton({
          icon: 'arrowLeft',
          buttonSize: 40,
          fg: C.text(this.isDark),
          bg: C.fill(this.isDark),
          onTap: () => router.back()
        })
        Blank()
        Text(this.tr('添加设备'))
          .fontSize(17)
          .fontWeight(FontWeight.Medium)
          .fontColor(C.text(this.isDark))
        Blank()
        Column()
          .width(40)
          .height(40)
      }
      .width('100%')
      .padding({ left: C.pagePadding, right: C.pagePadding, top: Layout.topInset(this.pageWidth), bottom: 8 })

      Scroll() {
        Row() {
          Column() {
          Column({ space: 6 }) {
            Text(this.tr('绑定一台新设备'))
              .fontSize(24)
              .fontWeight(FontWeight.Bold)
              .fontColor(C.text(this.isDark))

            Text(this.tr('在电脑端登录同一账号，即可自动发现设备'))
              .fontSize(TextStyles.body2)
              .fontColor(C.text2(this.isDark))
          }
          .width('100%')
          .alignItems(HorizontalAlign.Start)
          .padding({ top: 10, bottom: 16 })

          Row({ space: 6 }) {
            this.step('1', '安装主机端', 'Windows / macOS / Linux', true)
            this.step('2', '登录账号', '使用同一 Osmium 账号', true)
            this.step('3', '输入设备码', '9 位数字完成配对', false)
          }
          .width('100%')
          .padding({ top: 16, bottom: 16 })
          .borderRadius(16)
          .backgroundColor(C.card(this.isDark))
          .border({ width: 0.5, color: C.line(this.isDark) })

          Column({ space: 14 }) {
            Row() {
              Text(this.tr('设备码'))
                .fontSize(12)
                .fontColor(C.text3(this.isDark))
              Blank()
              Text(this.tr('9 位数字'))
                .fontSize(11)
                .fontColor(C.text3(this.isDark))
            }
            .width('100%')

            TextInput({ placeholder: '000 000 000', text: this.pretty(this.code) })
              .placeholderColor(C.text3(this.isDark))
              .fontColor(C.text(this.isDark))
              .fontSize(26)
              .fontWeight(FontWeight.Bold)
              .letterSpacing(3)
              .textAlign(TextAlign.Center)
              .backgroundColor(C.fill(this.isDark))
              .borderRadius(12)
              .height(64)
              .width('100%')
              .maxLength(11)
              .onChange((value: string) => {
                const digits = DeviceIdentity.normalize(value);
                this.code = digits.length > 9 ? digits.substring(0, 9) : digits;
              })

            Text(this.tr('设备名称（可选）'))
              .fontSize(12)
              .fontColor(C.text3(this.isDark))
              .width('100%')

            TextInput({ placeholder: this.tr('例如：书房主机'), text: this.name })
              .placeholderColor(C.text3(this.isDark))
              .fontColor(C.text(this.isDark))
              .fontSize(15)
              .backgroundColor(C.fill(this.isDark))
              .borderRadius(12)
              .height(50)
              .width('100%')
              .onChange((value: string) => {
                this.name = value;
              })

            GradientButton({
              label: this.connectionLabel(),
              icon: 'link',
              isEnabled: this.ready() && DeviceIdentity.findOnlineDevice(this.devices, this.code)?.allowRemote !== false,
              isDark: this.isDark,
              onTap: () => this.submit()
            })
          }
          .width('100%')
          .padding(16)
          .borderRadius(16)
          .backgroundColor(C.card(this.isDark))
          .border({ width: 0.5, color: C.line(this.isDark) })
          .margin({ top: 14 })

          Row({ space: 12 }) {
            Stack() {
              AppIcon({ name: 'qr', iconSize: 22, color: C.brand, strokeWidth: 1.9 })
            }
            .width(44)
            .height(44)
            .borderRadius(12)
            .backgroundColor(C.brandSoft(this.isDark))

            Column({ space: 3 }) {
              Text(this.tr('扫码添加设备'))
                .fontSize(14)
                .fontWeight(FontWeight.Medium)
                .fontColor(C.text(this.isDark))
              Text(this.tr('扫描电脑端显示的二维码'))
                .fontSize(11)
                .fontColor(C.text3(this.isDark))
            }
            .alignItems(HorizontalAlign.Start)
            .layoutWeight(1)

            AppIcon({ name: 'chevronRight', iconSize: 16, color: C.text3(this.isDark), strokeWidth: 2 })
          }
          .width('100%')
          .padding(14)
          .borderRadius(16)
          .backgroundColor(C.card(this.isDark))
          .border({ width: 0.5, color: C.line(this.isDark) })
          .margin({ top: 12 })
          .onClick(() => router.pushUrl({ url: 'pages/QrScanPage' }))

          Row({ space: 8 }) {
            AppIcon({ name: 'info', iconSize: 14, color: C.text3(this.isDark), strokeWidth: 2 })
            Text(this.tr('设备码可在电脑端 Osmium 主界面的「远程访问」中找到。绑定后可在任何地方安全连接。'))
              .fontSize(11.5)
              .fontColor(C.text3(this.isDark))
              .lineHeight(18)
              .layoutWeight(1)
          }
          .width('100%')
          .padding(14)
          .borderRadius(12)
          .backgroundColor(C.fill(this.isDark))
          .margin({ top: 16 })

          Column()
            .width('100%')
            .height(40)
          }
          .width('100%')
          .constraintSize({ maxWidth: Layout.formMax(this.pageWidth) })
          .padding({ left: C.pagePadding, right: C.pagePadding, top: 8 })
        }
        .width('100%')
        .justifyContent(FlexAlign.Center)
      }
      .scrollBar(BarState.Off)
      .edgeEffect(EdgeEffect.Spring)
      .align(Alignment.Top)
      .layoutWeight(1)
    }
    .width('100%')
    .height('100%')
    .backgroundColor(C.bg(this.isDark))
    .onAreaChange((oldArea: Area, newArea: Area) => {
      this.pageWidth = Number(newArea.width);
    })
  }
}
