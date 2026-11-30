// Lower-memory startup profile. Explicit safe=0 restores full mobile effects.
export function safeStartup(){
 if(typeof location==='undefined'||typeof navigator==='undefined')return false;
 const mode=new URLSearchParams(location.search).get('safe');
 return mode==='1'||mode!=='0'&&(/iPhone|iPad|iPod/i.test(navigator.userAgent)||navigator.maxTouchPoints>1&&/Macintosh/.test(navigator.userAgent));
}
