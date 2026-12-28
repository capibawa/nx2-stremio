package android.app;

import android.service.notification.StatusBarNotification;
import java.util.Collections;
import java.util.List;

public class NotificationManager {

	public void cancelAll() {}

	public void notify(String tag, int id, Notification notification) {}

	public void notify(int id, Notification notification) {}

	public void cancel(String tag, int id) {}

	public void cancel(int id) {}

	public void createNotificationChannel(NotificationChannel channel) {}

	public void createNotificationChannelGroup(NotificationChannelGroup v) {}

	public List<NotificationChannel> getNotificationChannels() {
		return Collections.emptyList();
	}

	public List<NotificationChannelGroup> getNotificationChannelGroups() {
		return Collections.emptyList();
	}

	public boolean areNotificationsEnabled() {
		return true;
	}

	public void deleteNotificationChannel(String channelId) {}

	public void createNotificationChannelGroups(List<NotificationChannelGroup> groups) {}

	public void createNotificationChannels(List<NotificationChannel> channels) {}

	public StatusBarNotification[] getActiveNotifications() {
		return new StatusBarNotification[0];
	}

	public NotificationChannel getNotificationChannel(String channel) {
		return null;
	}
}
