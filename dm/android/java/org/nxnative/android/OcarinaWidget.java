package org.nxnative.android;

import android.app.PendingIntent;
import android.appwidget.AppWidgetManager;
import android.appwidget.AppWidgetProvider;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.widget.RemoteViews;

// The home app owns the mask on launcher icons. A widget can display the
// original transparent artwork and open the same launcher entry point.
public final class OcarinaWidget extends AppWidgetProvider {
    @Override public void onUpdate(Context context, AppWidgetManager manager, int[] ids) {
        String pkg = context.getPackageName();
        int layout = context.getResources().getIdentifier("ocarina_widget", "layout", pkg);
        if (layout == 0) return;
        Intent open = Intent.makeMainActivity(new ComponentName(context, Launcher.class));
        PendingIntent tap = PendingIntent.getActivity(context, 0, open,
                PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);
        RemoteViews views = new RemoteViews(pkg, layout);
        views.setOnClickPendingIntent(android.R.id.icon, tap);
        manager.updateAppWidget(ids, views);
    }
}
