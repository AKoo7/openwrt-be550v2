# SPDX-License-Identifier: GPL-2.0-or-later

include $(TOPDIR)/rules.mk

PKG_NAME:=be550v2-i2cw
PKG_RELEASE:=1
PKG_LICENSE:=GPL-2.0-or-later

include $(INCLUDE_DIR)/package.mk

define Package/be550v2-i2cw
  SECTION:=utils
  CATEGORY:=Utilities
  TITLE:=LED controller I2C helper and display daemon for the Archer BE550 v2
  DEPENDS:=@TARGET_qualcommbe +kmod-i2c-core +libubus +libubox +libuci
endef

define Package/be550v2-i2cw/description
  Sends one I2C write message (I2C_RDWR) to a device, and provides
  be550v2-ledd, the event/state-machine daemon for the front LED display
  controller MCU on the Archer BE550 v2.
endef

define Build/Compile
	$(TARGET_CC) $(TARGET_CPPFLAGS) $(TARGET_CFLAGS) -Wall -Werror \
		-o $(PKG_BUILD_DIR)/be550v2-i2cw $(PKG_BUILD_DIR)/be550v2-i2cw.c \
		$(TARGET_LDFLAGS)
	$(TARGET_CC) $(TARGET_CPPFLAGS) $(TARGET_CFLAGS) -Wall -Werror \
		-o $(PKG_BUILD_DIR)/be550v2-ledd $(PKG_BUILD_DIR)/be550v2-ledd.c \
		$(TARGET_LDFLAGS) -lubus -lubox -luci
endef

define Package/be550v2-i2cw/install
	$(INSTALL_DIR) $(1)/usr/sbin
	$(INSTALL_BIN) $(PKG_BUILD_DIR)/be550v2-i2cw $(1)/usr/sbin/
	$(INSTALL_BIN) $(PKG_BUILD_DIR)/be550v2-ledd $(1)/usr/sbin/
endef

$(eval $(call BuildPackage,be550v2-i2cw))
