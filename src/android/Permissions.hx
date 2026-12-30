package android;

import android.callback.CallBack;

import lime._internal.backend.android.JNICache;

using StringTools;

/**
 * Utility class for handling Android permissions via JNI.
 */
#if android
class Permissions
{
	@:noCompletion private static var __callbacks:Map<Int, Bool->Void>;
	@:noCompletion private static var __nextRequestCode:Int = 0x4C00;

	/**
	 * Retrieves the list of permissions granted to the application.
	 *
	 * @return An array of granted permissions.
	 */
	public static function getGrantedPermissions():Array<String>
	{
		final getGrantedPermissionsJNI:Null<Dynamic> = JNICache.createStaticMethod('org/haxe/extension/Tools', 'getGrantedPermissions',
			'()[Ljava/lang/String;');

		if (getGrantedPermissionsJNI != null)
		{
			final permissions:Null<Array<String>> = getGrantedPermissionsJNI();

			if (permissions != null)
				return permissions;
		}

		return [];
	}

	/**
	 * Requests a specific permission from the user via a dialog.
	 *
	 * @param permissions The permissions to request. This should be in the format ['android.permission.PERMISSION_NAME'].
	 * @param requestCode The request code to associate with this permission request.
	 */
	public static function requestPermissions(permissions:Array<String>, requestCode:Int = 1):Void
	{
		final requestPermissionsJNI:Null<Dynamic> = JNICache.createStaticMethod('org/haxe/extension/Tools', 'requestPermissions', '([Ljava/lang/String;I)V');

		if (requestPermissionsJNI != null)
		{
			final nativePermissions:Array<String> = [];

			for (permission in permissions)
				nativePermissions.push(permission.startsWith('android.permission.') ? permission : 'android.permission.$permission');

			requestPermissionsJNI(nativePermissions, requestCode);
		}
	}

	/**
	 * Requests a specific permission from the user via a dialog, and tells whether it was granted.
	 *
	 * @param permission The permission to request, with or without `android.permission.` in front.
	 * @param callback Called with whether it was granted. Called right away if it already was.
	 */
	public static function requestPermission(permission:String, callback:Bool->Void):Void
	{
		// Android gives no result for these
		if (getGrantedPermissions().contains(permission.startsWith('android.permission.') ? permission : 'android.permission.$permission'))
		{
			callback(true);
			return;
		}

		if (__callbacks == null)
		{
			__callbacks = new Map();
			CallBack.init();
			CallBack.onRequestPermissionsResult.add(onResult);
		}

		final requestCode:Int = __nextRequestCode++;
		__callbacks.set(requestCode, callback);
		requestPermissions([permission], requestCode);
	}

	@:noCompletion
	private static function onResult(content:Dynamic):Void
	{
		final callback:Null<Bool->Void> = __callbacks.get(content.requestCode);

		if (callback == null)
			return;

		__callbacks.remove(content.requestCode);

		// Empty when the dialog was interrupted
		final results:Array<Int> = content.grantResults;
		callback(results.length > 0 && results[0] == 0);
	}
}
#end
