import { C, TextStyles } from '../common/Theme';
import { AppIcon } from '../common/Icons';
import { Layout } from '../common/Layout';
import { T } from '../common/I18n';
import { Device } from '../models/Models';
import { DeviceCard } from '../components/Cards';
import { Avatar, EmptyState, IconButton, SectionHeader } from '../components/Basics';
import { MessageCenterEntry } from '../components/MessageCenterEntry';

@Component
export struct DevicesView {
  @Link isDark: boolean;
  @Link devices: Device[];
  @Prop vpWidth: number = 360;
  @Prop userName: string = '访客';
  @Prop avatarText: string = 'O';
  @Prop loading: boolean = false;
  @Prop error: string = '';
  onConnect: (device: Device) => void = () => {
  };
  onMore: (device: Device) => void = () => {
  };
  onAdd: () => void = () => {
  };
  onScan: () => void = () => {
  };
  onHistory: () => void = () => {
  };
  onRefresh: () => void = () => {
  };
  onLogin: () => void = () => {
  };
  onAccount: () => void = () => {
  };

  @State query: string = '';
  @State filter: number = 0;
  @StorageLink('lang') lang: string = 'zh-Hans';

  private tr(key: string): string {
    return T.tl(key, this.lang);
  }

  private trf(key: string, a: string, b: string = '', c: string = ''): string {
    return T.fl(key, this.lang, a, b, c);
  }

  private greeting(): string {
    const hour = new Date().getHours();
    if (hour < 6) {
      return this.tr('夜深了');
    }
    if (hour < 12) {
      return this.tr('早上好');
    }
    if (hour < 18) {
      return this.tr('下午好');
    }
    return this.tr('晚上好');
  }

  private onlineCount(): number {
    let count = 0;
    for (let i = 0; i < this.devices.length; i++) {
      if (this.devices[i].isOnline) {
        count++;
      }
    }
    return count;
  }

  private filterCount(index: number): number {
    if (index === 1) {
      return this.onlineCount();
    }
    if (index === 2) {
      return this.devices.length - this.onlineCount();
    }
    return this.devices.length;
  }

  private filtered(): Device[] {
    const result: Device[] = [];
    const q = this.query.trim().toLowerCase();
    for (let i = 0; i < this.devices.length; i++) {
      const device = this.devices[i];
      if (this.filter === 1 && !device.isOnline) {
        continue;
      }
      if (this.filter === 2 && device.isOnline) {
        continue;
      }
      if (q.length > 0) {
        const name = device.displayName().toLowerCase();
        const id = device.deviceId.toLowerCase();
        if (name.indexOf(q) < 0 && id.indexOf(q) < 0) {
          continue;
        }
      }
      result.push(device);
    }
    return result;
  }

  @Builder
  quickAction(icon: string, label: string, action: () => void) {
    Column({ space: 6 }) {
      Stack() {
        AppIcon({ name: icon, iconSize: 18, color: C.brand, strokeWidth: 1.8 })
      }
      .width(34)
      .height(34)
      .borderRadius(11)
      .backgroundColor(C.brandSoft(this.isDark))

      Text(this.tr(label))
        .fontSize(TextStyles.caption)
        .fontColor(C.text2(this.isDark))
        .maxLines(1)
    }
    .layoutWeight(1)
    .padding({ top: 10, bottom: 10 })
    .onClick(action)
  }

  @Builder
  filterTab(index: number, label: string) {
    Row({ space: 4 }) {
      Text(this.tr(label))
        .fontSize(TextStyles.body2)
        .fontWeight(this.filter === index ? FontWeight.Medium : FontWeight.Normal)
        .fontColor(this.filter === index ? C.text(this.isDark) : C.text2(this.isDark))
      Text(this.filterCount(index).toString())
        .fontSize(TextStyles.tiny)
        .fontColor(this.filter === index ? C.text2(this.isDark) : C.text3(this.isDark))
    }
    .justifyContent(FlexAlign.Center)
    .layoutWeight(1)
    .height(30)
    .borderRadius(15)
    .backgroundColor(this.filter === index
      ? (this.isDark ? '#3A3A3C' : C.card(this.isDark))
      : Color.Transparent)
    .shadow(this.filter === index && !this.isDark
      ? { radius: 6, color: C.shadowColor(this.isDark), offsetX: 0, offsetY: 1 }
      : { radius: 0, color: Color.Transparent })
    .onClick(() => {
      this.filter = index;
    })
  }

  build() {
    Column() {
      Scroll() {
        Row() {
          Column() {
          Row({ space: 10 }) {
            Column({ space: 3 }) {
              Text(this.tr('设备'))
                .fontSize(30)
                .fontWeight(FontWeight.Bold)
                .fontColor(C.text(this.isDark))
              Text(this.greeting() + '，' + this.userName)
                .fontSize(TextStyles.body2)
                .fontColor(C.text2(this.isDark))
                .maxLines(1)
                .textOverflow({ overflow: TextOverflow.Ellipsis })
            }
            .alignItems(HorizontalAlign.Start)
            .layoutWeight(1)

            MessageCenterEntry({ isDark: this.isDark })
            IconButton({
              icon: 'plus',
              buttonSize: 40,
              fg: C.text(this.isDark),
              bg: C.fill(this.isDark),
              onTap: () => this.onAdd()
            })
            Stack() {
              Avatar({
                label: this.avatarText,
                avatarSize: 40,
                useIcon: true,
                from: C.fill(this.isDark),
                fg: C.text2(this.isDark)
              })
            }
            .width(40)
            .height(40)
            .onClick(() => this.onAccount())
          }
          .width('100%')
          .padding({ top: 6, bottom: 10 })

          Row({ space: 6 }) {
            Circle()
              .width(5)
              .height(5)
              .fill(C.green)
            Text(this.trf('{0} 台设备在线', this.onlineCount().toString()))
              .fontSize(TextStyles.caption)
              .fontColor(C.text3(this.isDark))
          }
          .width('100%')
          .padding({ left: 2, bottom: 12 })

          Row({ space: 8 }) {
            AppIcon({ name: 'search', iconSize: 17, color: C.text3(this.isDark), strokeWidth: 1.9 })
            TextInput({ placeholder: this.tr('搜索设备名称或设备码'), text: this.query })
              .placeholderColor(C.text3(this.isDark))
              .fontColor(C.text(this.isDark))
              .fontSize(TextStyles.body2)
              .backgroundColor(Color.Transparent)
              .padding(0)
              .height(40)
              .layoutWeight(1)
              .onChange((value: string) => {
                this.query = value;
              })
            if (this.query.length > 0) {
              Stack() {
                AppIcon({ name: 'x', iconSize: 12, color: C.text3(this.isDark), strokeWidth: 2 })
              }
              .width(20)
              .height(20)
              .borderRadius(10)
              .backgroundColor(C.fillStrong(this.isDark))
              .onClick(() => {
                this.query = '';
              })
            } else {
              Stack() {
                AppIcon({ name: 'refresh', iconSize: 15, color: C.text3(this.isDark), strokeWidth: 1.9 })
              }
              .width(28)
              .height(28)
              .onClick(() => this.onRefresh())
            }
          }
          .width('100%')
          .height(42)
          .padding({ left: 14, right: 6 })
          .borderRadius(21)
          .backgroundColor(C.fill(this.isDark))
          .margin({ top: 12 })

          Row() {
            this.filterTab(0, '全部')
            this.filterTab(1, '在线')
            this.filterTab(2, '离线')
          }
          .width('100%')
          .height(36)
          .padding(3)
          .borderRadius(18)
          .backgroundColor(C.fill(this.isDark))
          .margin({ top: 12 })

          Row() {
            this.quickAction('scan', '扫码连接', () => this.onScan())
            Divider()
              .vertical(true)
              .height(24)
              .strokeWidth(0.5)
              .color(C.line(this.isDark))
            this.quickAction('key', '设备码', () => this.onAdd())
            Divider()
              .vertical(true)
              .height(24)
              .strokeWidth(0.5)
              .color(C.line(this.isDark))
            this.quickAction('history', '最近连接', () => this.onHistory())
          }
          .width('100%')
          .margin({ top: 12 })
          .borderRadius(16)
          .backgroundColor(C.card(this.isDark))
          .border({ width: 0.5, color: C.line(this.isDark) })

          Row() {
            SectionHeader({
              title: '我的设备',
              isDark: this.isDark
            })
          }
          .width('100%')
          .margin({ top: 24 })

          if (this.error.length > 0 && this.devices.length > 0) {
            Row({ space: 8 }) {
              AppIcon({ name: 'alert', iconSize: 15, color: C.orange, strokeWidth: 2 })
              Text(this.tr(this.error))
                .fontSize(TextStyles.caption)
                .fontColor(C.orange)
                .layoutWeight(1)
            }
            .width('100%')
            .padding(12)
            .borderRadius(C.radiusSmall)
            .backgroundColor(C.orangeSoft(this.isDark))
            .margin({ bottom: 10 })
          }

          if (this.loading && this.devices.length === 0) {
            Column({ space: 10 }) {
              LoadingProgress()
                .width(30)
                .height(30)
                .color(C.brand)
              Text(this.tr('正在同步设备'))
                .fontSize(TextStyles.caption)
                .fontColor(C.text3(this.isDark))
            }
            .width('100%')
            .padding({ top: 48, bottom: 48 })
          } else if (this.devices.length === 0 && this.error.length > 0) {
            EmptyState({
              icon: 'alert',
              title: '设备加载失败',
              subtitle: this.error,
              action: '重新加载',
              accent: C.orange,
              isDark: this.isDark,
              onAction: () => this.onRefresh()
            })
          } else if (this.filtered().length === 0) {
            EmptyState({
              icon: 'devices',
              title: this.devices.length === 0 ? '还没有绑定设备' : '没有匹配的设备',
              subtitle: this.devices.length === 0
                ? '在电脑上安装 Osmium 主机端，然后使用设备码或扫码完成绑定。'
                : '试试其他关键词或筛选条件。',
              action: this.devices.length === 0 ? '添加第一台设备' : '清除筛选',
              isDark: this.isDark,
              onAction: () => {
                if (this.devices.length === 0) {
                  this.onAdd();
                } else {
                  this.query = '';
                  this.filter = 0;
                }
              }
            })
          } else if (Layout.isCompact(this.vpWidth)) {
            // Phone: one grouped HarmonyOS list instead of a stack of floating
            // cards. The container owns the surface; rows are separated by
            // hairline dividers aligned to the text column.
            Column() {
              ForEach(this.filtered(), (device: Device, index: number) => {
                DeviceCard({
                  name: device.displayName(),
                  tagColor: device.tagColor,
                  os: device.osVersion,
                  deviceId: device.deviceId,
                  online: device.isOnline,
                  allowRemote: device.allowRemote,
                  connectionHint: device.connectionHint(),
                  beingControlled: device.isBeingControlled,
                  isComputer: device.isComputer(),
                  lastActive: device.lastActiveText(this.lang),
                  tags: device.tags,
                  canWake: device.isOnline || device.allowRemotePower,
                  isDark: this.isDark,
                  grouped: true,
                  onConnect: () => this.onConnect(device),
                  onMore: () => this.onMore(device)
                })
                if (device.note.length > 0) {
                  Text(device.note)
                    .fontSize(TextStyles.caption)
                    .fontColor(C.text2(this.isDark))
                    .width('100%')
                    .padding({ left: 74, right: 16, bottom: 10 })
                }
                if (index < this.filtered().length - 1) {
                  Divider()
                    .strokeWidth(0.5)
                    .color(C.line(this.isDark))
                    .margin({ left: 74, right: 16 })
                }
              }, (device: Device) => device.deviceId + '|' + device.displayName() + '|' + device.isOnline + '|' +
                device.allowRemote + '|' + device.allowInput + '|' + device.isBeingControlled + '|' +
                device.tagColor + '|' + device.note)
            }
            .width('100%')
            .borderRadius(16)
            .backgroundColor(C.card(this.isDark))
            .border({ width: 0.5, color: C.line(this.isDark) })
            .clip(true)
          } else {
            Flex({ wrap: FlexWrap.Wrap, justifyContent: FlexAlign.SpaceBetween, alignItems: ItemAlign.Start }) {
              ForEach(this.filtered(), (device: Device) => {
                Column() {
                  DeviceCard({
                    name: device.displayName(),
                    tagColor: device.tagColor,
                    os: device.osVersion,
                    deviceId: device.deviceId,
                    online: device.isOnline,
                    allowRemote: device.allowRemote,
                    connectionHint: device.connectionHint(),
                    beingControlled: device.isBeingControlled,
                    isComputer: device.isComputer(),
                    lastActive: device.lastActiveText(this.lang),
                    tags: device.tags,
                    canWake: device.isOnline || device.allowRemotePower,
                    isDark: this.isDark,
                    onConnect: () => this.onConnect(device),
                    onMore: () => this.onMore(device)
                  })
                  if (device.note.length > 0) {
                    Text(device.note)
                      .fontSize(TextStyles.caption)
                      .fontColor(C.text2(this.isDark))
                      .width('100%')
                      .padding({ top: 4, left: 6, right: 6 })
                  }
                }
                .width(Layout.deviceCardWidth(this.vpWidth))
                .margin({ bottom: 10 })
              }, (device: Device) => device.deviceId + '|' + device.displayName() + '|' + device.isOnline + '|' +
                device.allowRemote + '|' + device.allowInput + '|' + device.isBeingControlled + '|' +
                device.tagColor + '|' + device.note)
            }
            .width('100%')
          }

          Column()
            .width('100%')
            .height(118)
          }
          .width('100%')
          .constraintSize({ maxWidth: Layout.contentMax(this.vpWidth) })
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
