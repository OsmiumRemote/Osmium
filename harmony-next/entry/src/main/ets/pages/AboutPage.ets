import { bundleManager, common } from '@kit.AbilityKit';
import { promptAction, router } from '@kit.ArkUI';
import { C, TextStyles } from '../common/Theme';
import { AppIcon } from '../common/Icons';
import { Layout } from '../common/Layout';
import { PROTOCOL_VERSION } from '../common/ProtocolVersion';
import { T } from '../common/I18n';
import { IconButton, SectionHeader } from '../components/Basics';
import { OsmiumApi } from '../services/OsmiumApi';

@Entry
@Component
struct AboutPage {
  @StorageLink('isDark') isDark: boolean = false;
  @StorageLink('lang') lang: string = 'zh-Hans';

  private tr(key: string): string {
    return T.tl(key, this.lang);
  }

  private trf(key: string, a: string, b: string = '', c: string = ''): string {
    return T.fl(key, this.lang, a, b, c);
  }
  @State pageWidth: number = 360;
  @State checkingUpdate: boolean = false;
  private pageVisible: boolean = false;

  aboutToAppear(): void {
    this.pageVisible = true;
  }

  aboutToDisappear(): void {
    this.pageVisible = false;
  }

  private async checkForUpdate(): Promise<void> {
    if (this.checkingUpdate) return;
    this.checkingUpdate = true;
    try {
      const installed = await bundleManager.getBundleInfoForSelf(bundleManager.BundleFlag.GET_BUNDLE_INFO_DEFAULT);
      const update = await OsmiumApi.checkForUpdate(this.lang);
      if (!this.pageVisible) return;
      if (update === null || update.versionCode <= installed.versionCode) {
        const message = update === null ? '暂无可下载的版本' : '已是最新版本';
        promptAction.showToast({ message: this.tr(message) });
        return;
      }
      const download = OsmiumApi.updateDownload(update);
      if (download.length === 0) {
        promptAction.showToast({ message: this.tr('暂无可下载的版本') });
        return;
      }
      AlertDialog.show({
        title: this.trf('发现新版本{0}', update.version),
        message: typeof update.notes === 'string' ? update.notes : '',
        primaryButton: { value: this.tr('取消'), action: () => {} },
        secondaryButton: { value: this.tr('下载更新'), action: () => this.openUrl(download) }
      });
    } catch (e) {
      if (this.pageVisible) promptAction.showToast({ message: this.tr('无法检查更新') });
    } finally {
      this.checkingUpdate = false;
    }
  }

  private openUrl(url: string): void {
    const context = getContext(this) as common.UIAbilityContext;
    context.openLink(url).catch(() => {
      promptAction.showToast({ message: this.tr('无法打开链接') });
    });
  }

  @Builder
  feature(icon: string, title: string, subtitle: string, accent: string) {
    Column({ space: 8 }) {
      Stack() {
        AppIcon({ name: icon, iconSize: 20, color: accent, strokeWidth: 1.9 })
      }
      .width(42)
      .height(42)
      .borderRadius(14)
      .backgroundColor(C.fill(this.isDark))

      Text(this.tr(title))
        .fontSize(13)
        .fontWeight(FontWeight.Medium)
        .fontColor(C.text(this.isDark))

      Text(this.tr(subtitle))
        .fontSize(10.5)
        .fontColor(C.text3(this.isDark))
        .textAlign(TextAlign.Center)
        .maxLines(2)
    }
    .layoutWeight(1)
    .padding({ top: 14, bottom: 14, left: 6, right: 6 })
    .borderRadius(18)
    .backgroundColor(C.card(this.isDark))
    .border({ width: 0.5, color: C.line(this.isDark) })
  }

  @Builder
  versionRow(label: string, value: string) {
    Row() {
      Text(this.tr(label))
        .fontSize(13)
        .fontColor(C.text2(this.isDark))
        .layoutWeight(1)
      Text(value)
        .fontSize(12.5)
        .fontWeight(FontWeight.Medium)
        .fontColor(C.text(this.isDark))
    }
    .width('100%')
    .padding({ top: 13, bottom: 13 })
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
        Text(this.tr('关于'))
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
          Row({ space: 14 }) {
            Image($r('app.media.osmium_logo'))
              .width(56)
              .height(56)
              .objectFit(ImageFit.Contain)
              .borderRadius(16)

            Column({ space: 4 }) {
              Text('Osmium')
                .fontSize(22)
                .fontWeight(FontWeight.Bold)
                .fontColor(C.text(this.isDark))

              Text(this.tr('For Harmony NEXT · 远程桌面与游戏串流'))
                .fontSize(TextStyles.caption)
                .fontColor(C.text2(this.isDark))

              Row({ space: 6 }) {
                Text('v' + PROTOCOL_VERSION)
                  .fontSize(10)
                  .fontWeight(FontWeight.Medium)
                  .fontColor(C.brand)
                  .padding({ left: 8, right: 8, top: 3, bottom: 3 })
                  .borderRadius(7)
                  .backgroundColor(C.brandSoft(this.isDark))
                Text('HarmonyOS NEXT')
                  .fontSize(10)
                  .fontColor(C.text2(this.isDark))
                  .padding({ left: 8, right: 8, top: 3, bottom: 3 })
                  .borderRadius(7)
                  .backgroundColor(C.fill(this.isDark))
              }
              .margin({ top: 2 })
            }
            .alignItems(HorizontalAlign.Start)
            .layoutWeight(1)
          }
          .width('100%')
          .padding(16)
          .borderRadius(16)
          .backgroundColor(C.card(this.isDark))
          .border({ width: 0.5, color: C.line(this.isDark) })

          Text('一生万物，万物归一')
            .fontSize(18)
            .fontWeight(FontWeight.Medium)
            .fontColor(C.text(this.isDark))
            .letterSpacing(1)
            .width('100%')
            .margin({ top: 24 })

          Text('One As All, All As One')
            .fontSize(11)
            .fontColor(C.brand)
            .letterSpacing(1.2)
            .width('100%')
            .margin({ top: 6 })

          Text(this.tr('Osmium 是一个开源的远程桌面与游戏串流方案，专注于低延迟、高画质与端到端加密。这个 HarmonyOS 版本使用原生 ArkTS 与鸿蒙设计语言重新构建了移动端体验。'))
            .fontSize(13)
            .fontColor(C.text2(this.isDark))
            .lineHeight(22)
            .width('100%')
            .margin({ top: 18 })

          Row({ space: 10 }) {
            this.feature('bolt', '低延迟', 'P2P 直连', C.brand)
            this.feature('video', '高画质', '4K 120FPS', C.purple)
            this.feature('shieldCheck', '更安全', 'AES-256', C.green)
          }
          .width('100%')
          .margin({ top: 16 })

          Row() {
            SectionHeader({ title: '技术栈', isDark: this.isDark })
          }
          .width('100%')
          .margin({ top: 22 })

          Flex({ wrap: FlexWrap.Wrap }) {
            ForEach(['ArkTS', 'ArkUI'],
              (item: string) => {
                Text(item)
                  .fontSize(11.5)
                  .fontColor(C.text2(this.isDark))
                  .padding({ left: 11, right: 11, top: 6, bottom: 6 })
                  .borderRadius(9)
                  .backgroundColor(C.card(this.isDark))
                  .border({ width: 0.5, color: C.line(this.isDark) })
                  .margin({ right: 8, bottom: 8 })
              }, (item: string) => item)
          }
          .width('100%')

          Row() {
            SectionHeader({ title: '链接', isDark: this.isDark })
          }
          .width('100%')
          .margin({ top: 14 })

          Column() {
            Row({ space: 12 }) {
              Stack() {
                AppIcon({ name: 'code', iconSize: 18, color: C.text(this.isDark), strokeWidth: 1.9 })
              }
              .width(38)
              .height(38)
              .borderRadius(12)
              .backgroundColor(C.fill(this.isDark))
              Column({ space: 2 }) {
                Text(this.tr('GitHub 仓库'))
                  .fontSize(14)
                  .fontColor(C.text(this.isDark))
                Text('github.com/OsmiumRemote/Osmium')
                  .fontSize(10.5)
                  .fontColor(C.text3(this.isDark))
              }
              .alignItems(HorizontalAlign.Start)
              .layoutWeight(1)
              AppIcon({ name: 'external', iconSize: 15, color: C.text3(this.isDark), strokeWidth: 2 })
            }
            .width('100%')
            .padding(14)
            .onClick(() => this.openUrl('https://github.com/OsmiumRemote/Osmium'))

            Divider()
              .strokeWidth(0.7)
              .color(C.line(this.isDark))
              .margin({ left: 64, right: 14 })

            Row({ space: 12 }) {
              Stack() {
                AppIcon({ name: 'website', iconSize: 18, color: C.brand, strokeWidth: 1.9 })
              }
              .width(38)
              .height(38)
              .borderRadius(12)
              .backgroundColor(C.brandSoft(this.isDark))
              Column({ space: 2 }) {
                Text(this.tr('官方网站'))
                  .fontSize(14)
                  .fontColor(C.text(this.isDark))
                Text('osmiumremote.org')
                  .fontSize(10.5)
                  .fontColor(C.text3(this.isDark))
              }
              .alignItems(HorizontalAlign.Start)
              .layoutWeight(1)
              AppIcon({ name: 'external', iconSize: 15, color: C.text3(this.isDark), strokeWidth: 2 })
            }
            .width('100%')
            .padding(14)
            .onClick(() => this.openUrl('https://osmiumremote.org'))
          }
          .width('100%')
          .borderRadius(16)
          .backgroundColor(C.card(this.isDark))
          .border({ width: 0.5, color: C.line(this.isDark) })
          .clip(true)

          Row() {
            SectionHeader({ title: '版本信息', isDark: this.isDark })
          }
          .width('100%')
          .margin({ top: 14 })

          Column() {
            this.versionRow('内核版本', PROTOCOL_VERSION)
            Divider()
              .strokeWidth(0.7)
              .color(C.line(this.isDark))
            this.versionRow('客户端版本', PROTOCOL_VERSION)
            Divider()
              .strokeWidth(0.7)
              .color(C.line(this.isDark))
            this.versionRow('构建日期', '2026年12月6日')
            Divider()
              .strokeWidth(0.7)
              .color(C.line(this.isDark))
            Button(this.tr(this.checkingUpdate ? '正在检查更新' : '检查更新'))
              .type(ButtonType.Normal)
              .enabled(!this.checkingUpdate)
              .borderRadius(10)
              .backgroundColor(C.brand)
              .margin({ top: 8, bottom: 12 })
              .onClick(() => {
                this.checkForUpdate();
              })
          }
          .width('100%')
          .padding({ left: 14, right: 14 })
          .borderRadius(16)
          .backgroundColor(C.card(this.isDark))
          .border({ width: 0.5, color: C.line(this.isDark) })
          .clip(true)

          Row() {
            SectionHeader({ title: '开发团队', isDark: this.isDark })
          }
          .width('100%')
          .margin({ top: 14 })

          Column() {
            Row({ space: 12 }) {
              Stack() {
                AppIcon({ name: 'code', iconSize: 18, color: C.brand, strokeWidth: 1.9 })
              }
              .width(38)
              .height(38)
              .borderRadius(12)
              .backgroundColor(C.brandSoft(this.isDark))
              Column({ space: 2 }) {
                Text('Xiaobocm')
                  .fontSize(14)
                  .fontColor(C.text(this.isDark))
                Text(this.tr('核心开发') + ' · github.com/xiaobocm')
                  .fontSize(10.5)
                  .fontColor(C.text3(this.isDark))
                  .maxLines(1)
                  .textOverflow({ overflow: TextOverflow.Ellipsis })
              }
              .alignItems(HorizontalAlign.Start)
              .layoutWeight(1)
              AppIcon({ name: 'external', iconSize: 15, color: C.text3(this.isDark), strokeWidth: 2 })
            }
            .width('100%')
            .padding(14)
            .onClick(() => this.openUrl('https://github.com/xiaobocm'))

            Divider()
              .strokeWidth(0.7)
              .color(C.line(this.isDark))
              .margin({ left: 64, right: 14 })

            Row({ space: 12 }) {
              Stack() {
                AppIcon({ name: 'chat', iconSize: 18, color: C.purple, strokeWidth: 1.9 })
              }
              .width(38)
              .height(38)
              .borderRadius(12)
              .backgroundColor(C.purpleSoft(this.isDark))
              Column({ space: 2 }) {
                Text('CodeCubist')
                  .fontSize(14)
                  .fontColor(C.text(this.isDark))
                Text(this.tr('团队对接') + ' · github.com/CodeCubist')
                  .fontSize(10.5)
                  .fontColor(C.text3(this.isDark))
                  .maxLines(1)
                  .textOverflow({ overflow: TextOverflow.Ellipsis })
              }
              .alignItems(HorizontalAlign.Start)
              .layoutWeight(1)
              AppIcon({ name: 'external', iconSize: 15, color: C.text3(this.isDark), strokeWidth: 2 })
            }
            .width('100%')
            .padding(14)
            .onClick(() => this.openUrl('https://github.com/CodeCubist'))

            Divider()
              .strokeWidth(0.7)
              .color(C.line(this.isDark))
              .margin({ left: 64, right: 14 })

            Row({ space: 12 }) {
              Stack() {
                AppIcon({ name: 'layers', iconSize: 18, color: C.orange, strokeWidth: 1.9 })
              }
              .width(38)
              .height(38)
              .borderRadius(12)
              .backgroundColor(C.orangeSoft(this.isDark))
              Column({ space: 2 }) {
                Text('Osmium Team')
                  .fontSize(14)
                  .fontColor(C.text(this.isDark))
                Text(this.tr('项目维护') + ' · github.com/OsmiumRemote')
                  .fontSize(10.5)
                  .fontColor(C.text3(this.isDark))
                  .maxLines(1)
                  .textOverflow({ overflow: TextOverflow.Ellipsis })
              }
              .alignItems(HorizontalAlign.Start)
              .layoutWeight(1)
              AppIcon({ name: 'external', iconSize: 15, color: C.text3(this.isDark), strokeWidth: 2 })
            }
            .width('100%')
            .padding(14)
            .onClick(() => this.openUrl('https://github.com/OsmiumRemote'))
          }
          .width('100%')
          .borderRadius(16)
          .backgroundColor(C.card(this.isDark))
          .border({ width: 0.5, color: C.line(this.isDark) })
          .clip(true)

          Column({ space: 5 }) {
            Text('Osmium For Harmony NEXT')
              .fontSize(11)
              .fontWeight(FontWeight.Medium)
              .fontColor(C.text3(this.isDark))
            Text('A project of Osmium Dev Team & Xiaobocm')
              .fontSize(10)
              .fontColor(C.text3(this.isDark))
            Text('All rights reserved.')
              .fontSize(10)
              .fontColor(C.text4(this.isDark))
          }
          .width('100%')
          .alignItems(HorizontalAlign.Center)
          .margin({ top: 28, bottom: 40 })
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
