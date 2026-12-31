package android;

import lime._internal.backend.android.JNICache;

import android.Permissions;

import haxe.io.Path;

import lime.app.Event;
import lime.math.Rectangle;
import lime.utils.Log;
import lime.system.JNI;

#if sys
import sys.FileSystem;
#end

/**
 * A utility class for interacting with native Android functionality via JNI.
 */
#if android
class Tools
{
	/**
	 * The result code for `DATA_FOLDER_CLOSED` activity.
	 */
	public static var DATA_FOLDER_CLOSED(get, never):Int;

	@:noCompletion
	static function get_DATA_FOLDER_CLOSED():Int
	{
		final field:Null<JNIStaticField> = JNICache.createStaticField('org/haxe/extension/Tools', 'DATA_FOLDER_CLOSED', 'I');

		return field != null ? field.get() : 0;
	}

	/**
	 * Opens the data folder on an Android device using JNI.
	 */
	public static function openDataFolder():Void
	{
		final openDataFolderJNI:Null<Dynamic> = JNICache.createStaticMethod('org/haxe/extension/Tools', 'openDataFolder', '(I)V');

		if (openDataFolderJNI != null)
			openDataFolderJNI(DATA_FOLDER_CLOSED);
	}

	/**
	 * Prompt the user to install a specific APK file.
	 *
	 * @param path The absolute path to the APK file.
	 */
	public static function installPackage(path:String):Void
	{
		final installPackageJNI:Null<Dynamic> = JNICache.createStaticMethod('org/haxe/extension/Tools', 'installPackage', '(Ljava/lang/String;)Z');

		if (installPackageJNI != null && !installPackageJNI(path))
		{
			Log.warn('"REQUEST_INSTALL_PACKAGES" permission and "Install apps from external sources" setting must be granted to this app in order to install a '
				+ Path.extension(path).toUpperCase()
				+ ' file.');
		}
	}

	/**
	 * Adds the security flag to the application's window.
	 */
	public static function enableAppSecure():Void
	{
		final enableAppSecureJNI:Null<Dynamic> = JNICache.createStaticMethod('org/haxe/extension/Tools', 'enableAppSecure', '()V');

		if (enableAppSecureJNI != null)
			enableAppSecureJNI();
	}

	/**
	 * Clears the security flag from the application's window.
	 */
	public static function disableAppSecure():Void
	{
		final disableAppSecureJNI:Null<Dynamic> = JNICache.createStaticMethod('org/haxe/extension/Tools', 'disableAppSecure', '()V');

		if (disableAppSecureJNI != null)
			disableAppSecureJNI();
	}

	/**
	 * Launches an application by its package name.
	 *
	 * @param packageName The package name of the application to launch.
	 * @param requestCode The request code to pass along with the launch request.
	 */
	public static function launchPackage(packageName:String, requestCode:Int = 1):Void
	{
		final launchPackageJNI:Null<Dynamic> = JNICache.createStaticMethod('org/haxe/extension/Tools', 'launchPackage', '(Ljava/lang/String;I)V');

		if (launchPackageJNI != null)
			launchPackageJNI(packageName, requestCode);
	}

	/**
	 * Shows an alert dialog with optional positive and negative buttons.
	 *
	 * @param title The title of the alert dialog.
	 * @param message The message content of the alert dialog.
	 * @param positiveButton Optional data for the positive button.
	 * @param negativeButton Optional data for the negative button.
	 */
	public static function showAlertDialog(title:String, message:String, ?positiveButton:ButtonData, ?negativeButton:ButtonData):Void
	{
		if (positiveButton == null)
			positiveButton = {name: null, func: null};

		if (negativeButton == null)
			negativeButton = {name: null, func: null};

		final showAlertDialogJNI:Null<Dynamic> = JNICache.createStaticMethod('org/haxe/extension/Tools', 'showAlertDialog',
			'(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Lorg/haxe/lime/HaxeObject;Ljava/lang/String;Lorg/haxe/lime/HaxeObject;)V');

		if (showAlertDialogJNI != null)
		{
			showAlertDialogJNI(title, message, positiveButton.name, new ButtonListener(positiveButton.func), negativeButton.name,
				new ButtonListener(negativeButton.func));
		}
	}

	/**
	 * Checks if the device is rooted, by looking for the `su` command. Starting it would ask the user
	 * for permission, and wait for the shell it opens. Tools that hide the root from apps hide it here too.
	 *
	 * @return `true` if the device is rooted; `false` otherwise.
	 */
	public static function isRooted():Bool
	{
		#if sys
		final folders:Array<String> = (Sys.getEnv('PATH') ?? '').split(':').concat([
			'/system/bin', '/system/xbin', '/system/sbin', '/sbin', '/su/bin', '/vendor/bin', '/odm/bin', '/system/sd/xbin', '/data/local/bin',
			'/data/local/xbin', '/data/local'
		]);

		for (folder in folders)
			if (folder.length > 0 && FileSystem.exists(Path.join([folder, 'su'])))
				return true;
		#end
		return false;
	}

	/**
	 * Checks if the device has Dolby Atmos support.
	 *
	 * @return `true` if the device has Dolby Atmos support; `false` otherwise.
	 */
	public static function isDolbyAtmos():Bool
	{
		final isDolbyAtmosJNI:Null<Dynamic> = JNICache.createStaticMethod('org/haxe/extension/Tools', 'isDolbyAtmos', '()Z');

		return isDolbyAtmosJNI != null && isDolbyAtmosJNI();
	}

	/**
	 * Shows a minimal notification with a title and message.
	 *
	 * @param title The title of the notification.
	 * @param message The message content of the notification.
	 * @param channelID Optional ID of the notification channel.
	 * @param channelName Optional name of the notification channel.
	 * @param ID Optional unique ID for the notification.
	 */
	public static function showNotification(title:String, message:String, ?channelID:String = 'unknown_channel', ?channelName:String = 'Unknown Channel',
			?ID:Int = 1):Void
	{
		final showNotificationJNI:Null<Dynamic> = JNICache.createStaticMethod('org/haxe/extension/Tools', 'showNotification',
			'(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;I)V');

		if (showNotificationJNI != null)
			showNotificationJNI(title, message, channelID, channelName, ID);
	}

	/**
	 * Retrieves the dimensions of display cutouts (notches) as an array of rectangles.
	 *
	 * On devices with Android 9.0 (Pie) or higher, this function returns the areas of the screen
	 * occupied by display cutouts, such as notches or camera holes. Each cutout is represented
	 * by a `lime.math.Rectangle` object indicating its position and size.
	 *
	 * @return An array of `lime.math.Rectangle` objects representing the cutout areas. If there
	 *         are no cutouts or if the device does not support cutouts, an empty array is returned.
	 */
	public static function getCutoutDimensions():Array<Rectangle>
	{
		final getCutoutDimensionsJNI:Null<Dynamic> = JNICache.createStaticMethod('org/haxe/extension/Tools', 'getCutoutDimensions',
			'()[Landroid/graphics/Rect;');

		if (getCutoutDimensionsJNI == null)
			return [];

		final topJNI:Null<JNIMemberField> = JNICache.createMemberField('android/graphics/Rect', 'top', 'I');
		final leftJNI:Null<JNIMemberField> = JNICache.createMemberField('android/graphics/Rect', 'left', 'I');
		final rightJNI:Null<JNIMemberField> = JNICache.createMemberField('android/graphics/Rect', 'right', 'I');
		final bottomJNI:Null<JNIMemberField> = JNICache.createMemberField('android/graphics/Rect', 'bottom', 'I');

		if (topJNI == null || leftJNI == null || rightJNI == null || bottomJNI == null)
			return [];

		final handles:Null<Array<Dynamic>> = getCutoutDimensionsJNI();

		if (handles == null)
			return [];

		final rectangles:Array<Rectangle> = [];

		for (handle in handles)
		{
			if (handle == null)
				continue;

			final top:Int = topJNI.get(handle);
			final left:Int = leftJNI.get(handle);
			final right:Int = rightJNI.get(handle);
			final bottom:Int = bottomJNI.get(handle);

			rectangles.push(new Rectangle(left, top, right - left, bottom - top));
		}

		return rectangles;
	}

	/**
	 * Sets the activity's title.
	 *
	 * @param title The title to set for the activity.
	 * @return `true` if the title was successfully set; `false` otherwise.
	 */
	public static function setActivityTitle(title:String):Bool
	{
		final setActivityTitleJNI:Null<Dynamic> = JNICache.createStaticMethod('org/libsdl/app/SDLActivity', 'setActivityTitle', '(Ljava/lang/String;)Z');

		return setActivityTitleJNI != null && setActivityTitleJNI(title);
	}

	/**
	 * Minimizes the application's window.
	 */
	public static function minimizeWindow():Void
	{
		final minimizeWindowJNI:Null<Dynamic> = JNICache.createStaticMethod('org/libsdl/app/SDLActivity', 'minimizeWindow', '()V');

		if (minimizeWindowJNI != null)
			minimizeWindowJNI();
	}

	/**
	 * Checks if the device is running Android TV.
	 *
	 * @return `true` if the device is running Android TV; `false` otherwise.
	 */
	public static function isAndroidTV():Bool
	{
		final isAndroidTVJNI:Null<Dynamic> = JNICache.createStaticMethod('org/libsdl/app/SDLActivity', 'isAndroidTV', '()Z');

		return isAndroidTVJNI != null && isAndroidTVJNI();
	}

	/**
	 * Checks if the device is a tablet.
	 *
	 * @return `true` if the device is a tablet; `false` otherwise.
	 */
	public static function isTablet():Bool
	{
		final isTabletJNI:Null<Dynamic> = JNICache.createStaticMethod('org/libsdl/app/SDLActivity', 'isTablet', '()Z');

		return isTabletJNI != null && isTabletJNI();
	}

	/**
	 * Checks if the device is a Chromebook.
	 *
	 * @return `true` if the device is a Chromebook; `false` otherwise.
	 */
	public static function isChromebook():Bool
	{
		final isChromebookJNI:Null<Dynamic> = JNICache.createStaticMethod('org/libsdl/app/SDLActivity', 'isChromebook', '()Z');

		return isChromebookJNI != null && isChromebookJNI();
	}

	/**
	 * Checks if the device is running in DeX Mode.
	 *
	 * @return `true` if the device is running in DeX Mode; `false` otherwise.
	 */
	public static function isDeXMode():Bool
	{
		final isDeXModeJNI:Null<Dynamic> = JNICache.createStaticMethod('org/libsdl/app/SDLActivity', 'isDeXMode', '()Z');

		return isDeXModeJNI != null && isDeXModeJNI();
	}

	/**
	 * Checks if the application is running on Google Play Games on PC.
	 *
	 * @return `true` if it is; `false` otherwise.
	 */
	public static function isGooglePlayOnPC():Bool
	{
		final isGooglePlayOnPCJNI:Null<Dynamic> = JNICache.createStaticMethod('org/libsdl/app/SDLActivity', 'isGooglePlayOnPC', '()Z');

		return isGooglePlayOnPCJNI != null && isGooglePlayOnPCJNI();
	}

	/**
	 * Gets the form factor of the device.
	 *
	 * @return `"desktop"`, `"tv"`, `"headset"`, `"tablet"` or `"phone"`; `""` if it can't be asked.
	 */
	public static function getDeviceFormFactor():String
	{
		final getDeviceFormFactorJNI:Null<Dynamic> = JNICache.createStaticMethod('org/libsdl/app/SDLActivity', 'getDeviceFormFactor', '()Ljava/lang/String;');

		return getDeviceFormFactorJNI != null ? getDeviceFormFactorJNI() : '';
	}
}

/**
 * Data structure for defining button properties in an alert dialog.
 */
@:noCompletion
private typedef ButtonData =
{
	name:String,
	// The name or label of the button.
	func:Void->Void
	// The callback function to execute when the button is clicked.
}

/**
 * Listener class for handling button click events in an alert dialog.
 */
@:keep
@:noCompletion
private class ButtonListener #if !macro implements JNISafety #end
{
	private var onClickEvent:Event<Void->Void> = new Event<Void->Void>();

	/**
	 * Creates a new button listener with a specified callback function.
	 *
	 * @param clickCallback The function to execute when the button is clicked.
	 */
	public function new(clickCallback:Void->Void):Void
	{
		if (clickCallback != null)
			onClickEvent.add(clickCallback);
	}

	#if !macro
	@:runOnMainThread
	#end
	public function onClick():Void
	{
		onClickEvent.dispatch();
	}
}
#end
