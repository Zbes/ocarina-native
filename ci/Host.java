package ci.ocarina.widgetcheck;

import android.app.Activity;
import android.appwidget.*;
import android.content.ComponentName;
import android.graphics.Rect;
import android.os.Bundle;
import android.util.Log;
import android.view.*;
import android.widget.FrameLayout;
import android.widget.ImageView;

public final class Host extends Activity {
    private AppWidgetHost host;
    private boolean image;
    private Rect tap;

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(0xff182333);
        setContentView(root);
        ComponentName provider = new ComponentName("dev.ocarinanative.zbes", "org.nxnative.android.OcarinaWidget");
        AppWidgetManager manager = AppWidgetManager.getInstance(this);
        host = new AppWidgetHost(this, 6);
        int id = host.allocateAppWidgetId();
        if (!manager.bindAppWidgetIdIfAllowed(id, provider))
            throw new AssertionError("Widget bind refused");
        AppWidgetProviderInfo info = manager.getAppWidgetInfo(id);
        if (info == null || !provider.equals(info.provider))
            throw new AssertionError("Unexpected widget provider");
        AppWidgetHostView widget = host.createView(this, id, info);
        host.startListening();
        int size = (int)(160 * getResources().getDisplayMetrics().density);
        root.addView(widget, new FrameLayout.LayoutParams(size, size, Gravity.CENTER));
        widget.updateAppWidgetSize(null, 160, 160, 160, 160);

        // A default layout or the host's error label cannot pass. Wait for
        // the provider's image and its actual PendingIntent click handler.
        widget.postOnAnimation(new Runnable() {
            @Override public void run() {
                tap = null;
                image = false;
                for (int i=0; i<widget.getChildCount(); i++) inspect(widget.getChildAt(i));
                if (tap != null && image && widget.hasWindowFocus()) {
                    Log.i("OCWidgetCI", "READY " + tap.centerX() + " " + tap.centerY());
                } else widget.postOnAnimation(this);
            }
        });
    }

    private void inspect(View view) {
        Rect bounds = new Rect();
        if (!view.getGlobalVisibleRect(bounds)) return;
        if (view instanceof ImageView && ((ImageView)view).getDrawable() != null) image = true;
        if (view.hasOnClickListeners()) tap = bounds;
        if (view instanceof ViewGroup) {
            ViewGroup children = (ViewGroup)view;
            for (int i=0; i<children.getChildCount(); i++) inspect(children.getChildAt(i));
        }
    }

    @Override protected void onDestroy() {
        if (host != null) {
            host.stopListening();
            host.deleteHost();
        }
        super.onDestroy();
    }
}
