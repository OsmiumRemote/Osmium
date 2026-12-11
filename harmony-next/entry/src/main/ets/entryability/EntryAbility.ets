import { AbilityConstant, ConfigurationConstant, UIAbility, Want } from '@kit.AbilityKit';
import { hilog } from '@kit.PerformanceAnalysisKit';
import { window } from '@kit.ArkUI';
import { Store } from '../services/Store';
import { ThemeManager } from '../services/ThemeManager';
import { Layout } from '../common/Layout';
import { MessageCenter } from '../services/MessageCenter';

const DOMAIN = 0x0F1E;

export default class EntryAbility extends UIAbility {
  private windowReady: boolean = false;

  onCreate(want: Want, launchParam: AbilityConstant.LaunchParam): void {
    try {
      this.context.getApplicationContext().setColorMode(ConfigurationConstant.ColorMode.COLOR_MODE_NOT_SET);
    } catch (err) {
      hilog.error(DOMAIN, 'Osmium', 'Failed to set colorMode: %{public}s', JSON.stringify(err));
    }
    Store.init(this.context);
    ThemeManager.bootstrap(this.context);
    hilog.info(DOMAIN, 'Osmium', 'Ability onCreate');
  }

  onDestroy(): void {
    MessageCenter.stop();
    hilog.info(DOMAIN, 'Osmium', 'Ability onDestroy');
  }

  onWindowStageCreate(windowStage: window.WindowStage): void {
    const mainWindow = windowStage.getMainWindowSync();
    mainWindow.setWindowLayoutFullScreen(true).catch(() => {
    });
    // Phones keep the portrait shell; tablets and 2in1 devices follow the
    // window shape so split-screen and resizable PC windows stay usable.
    if (Layout.isPhone()) {
      mainWindow.setPreferredOrientation(window.Orientation.PORTRAIT).catch(() => {
      });
    }
    const dark = ThemeManager.resolve(Store.getString('themeMode', 'system'), this.context);
    mainWindow.setWindowSystemBarProperties({
      statusBarColor: '#00000000',
      navigationBarColor: '#00000000',
      statusBarContentColor: dark ? '#FFFFFF' : '#000000',
      navigationBarContentColor: dark ? '#FFFFFF' : '#000000'
    }).catch(() => {
    });

    windowStage.loadContent('pages/Index', (err) => {
      if (err.code) {
        hilog.error(DOMAIN, 'Osmium', 'Failed to load content: %{public}s', JSON.stringify(err));
        return;
      }
      ThemeManager.bootstrap(this.context);
      this.windowReady = true;
      MessageCenter.start(this.context);
      hilog.info(DOMAIN, 'Osmium', 'Succeeded in loading content');
    });
  }

  onWindowStageDestroy(): void {
    this.windowReady = false;
    MessageCenter.stop();
    hilog.info(DOMAIN, 'Osmium', 'Ability onWindowStageDestroy');
  }

  onForeground(): void {
    if (this.windowReady) MessageCenter.start(this.context);
    hilog.info(DOMAIN, 'Osmium', 'Ability onForeground');
  }

  onBackground(): void {
    MessageCenter.stop();
    hilog.info(DOMAIN, 'Osmium', 'Ability onBackground');
  }
}
