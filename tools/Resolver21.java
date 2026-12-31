import java.net.*;
import java.io.*;
import javax.net.ssl.*;
import org.json.*;

public final class Resolver21 {
    static final String HOST = "sg-downloader-api.hoyoverse.com";
    static long ms() { return System.nanoTime()/1000000; }
    static InetAddress resolve(String provider) throws Exception {
        if (provider.equals("android")) return InetAddress.getAllByName(HOST)[0];
        HttpsURLConnection con=(HttpsURLConnection)new URL("https://"+provider+"?name="+HOST+"&type=A").openConnection();
        con.setConnectTimeout(6000);
        con.setReadTimeout(6000);
        con.setInstanceFollowRedirects(false);
        con.setRequestProperty("Accept","application/dns-json");
        try (BufferedReader r=new BufferedReader(new InputStreamReader(con.getInputStream(),"UTF-8"))) {
            StringBuilder b=new StringBuilder();
            for(String line;(line=r.readLine())!=null;) b.append(line);
            JSONArray a=new JSONObject(b.toString()).getJSONArray("Answer");
            for(int i=0;i<a.length();i++){
                JSONObject x=a.getJSONObject(i);
                String ip=x.optString("data");
                if(x.optInt("type")==1 && ip.matches("[0-9]{1,3}(\\.[0-9]{1,3}){3}")) return InetAddress.getByName(ip);
            }
            throw new UnknownHostException();
        } finally { con.disconnect(); }
    }
    public static void main(String[] args) {
        for(int i=1;i<=3;i++) for(String p:new String[]{"android","dns.google/resolve","cloudflare-dns.com/dns-query"}){
            long t=ms();
            String stage="resolve";
            try(Socket raw=new Socket()){
                InetAddress ip=resolve(p);
                long d=ms();
                stage="connect";
                raw.connect(new InetSocketAddress(ip,443),6000);
                raw.setSoTimeout(6000);
                long c=ms();
                stage="tls";
                try(SSLSocket s=(SSLSocket)((SSLSocketFactory)SSLSocketFactory.getDefault()).createSocket(raw,HOST,443,true)){
                    SSLParameters params=s.getSSLParameters();
                    params.setEndpointIdentificationAlgorithm("HTTPS");
                    s.setSSLParameters(params);
                    s.startHandshake();
                    long h=ms();
                    stage="http";
                    s.getOutputStream().write(("GET /downloader/sophon/api/getParamsConfig HTTP/1.1\r\nHost: "+HOST+"\r\nConnection: close\r\n\r\n").getBytes("US-ASCII"));
                    String status=new BufferedReader(new InputStreamReader(s.getInputStream(),"US-ASCII")).readLine();
                    if(status==null || !status.matches("HTTP/1\\.[01] [1-5][0-9]{2}.*")) throw new IOException();
                    System.out.println(i+" "+p+" ip="+ip.getHostAddress()+" dns="+(d-t)+" tcp="+(c-d)+" tls="+(h-c)+" http="+(ms()-h)+" status="+status.substring(9,12));
                }
            } catch(Exception e){ System.out.println(i+" "+p+" failed="+stage+" "+e.getClass().getSimpleName()); }
        }
    }
}

