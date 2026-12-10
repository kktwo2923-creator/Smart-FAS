#!/system/bin/sh
[ "$ARCH" = arm64 ] || [ "$(getprop ro.product.cpu.abi)" = arm64-v8a ] || abort '仅支持 arm64 Android'
for f in bin/smartfas bin/fas-toast.dex webroot/index.html webroot/app.js webroot/bridge.js service.sh; do
  [ -s "$MODPATH/$f" ] || abort "文件缺失: $f"
done
set_perm_recursive "$MODPATH" 0 0 0755 0644
set_perm "$MODPATH/bin/smartfas" 0 0 0755
set_perm "$MODPATH/bin/fas-toast.dex" 0 0 0444
set_perm "$MODPATH/service.sh" 0 0 0755
set_perm "$MODPATH/uninstall.sh" 0 0 0755
ui_print 'Smart FAS 预览版。首次默认关闭；现有私有配置保留。'
ui_print '重启后打开模块 WebUI，先添加游戏并选择只观察。'
