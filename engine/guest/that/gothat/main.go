// Chương trình thử lớn bằng Go: goroutine, net/http hai chiều, os/exec, mã hóa, TLS, tệp, thời gian. In ra phải giống hệt bản Linux.
package main

import (
	"bufio"
	"bytes"
	"compress/flate"
	"context"
	"crypto/aes"
	"crypto/cipher"
	"crypto/ecdsa"
	"crypto/ed25519"
	"crypto/elliptic"
	"crypto/hmac"
	"crypto/md5"
	"crypto/rand"
	"crypto/rsa"
	"crypto/sha256"
	"crypto/sha512"
	"crypto/tls"
	"crypto/x509"
	"crypto/x509/pkix"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"io/fs"
	"math/big"
	"net"
	"net/http"
	"os"
	"os/exec"
	"os/signal"
	"path/filepath"
	"regexp"
	"sort"
	"strings"
	"sync"
	"sync/atomic"
	"text/template"
	"time"
)

func must(err error) {
	if err != nil {
		fmt.Println("LOI:", err)
		os.Exit(1)
	}
}

func child() {
	in := bufio.NewScanner(os.Stdin)
	n := 0
	for in.Scan() {
		n++
		fmt.Printf("con %d %s %s\n", n, strings.ToUpper(in.Text()), os.Getenv("THU"))
	}
	fmt.Fprintln(os.Stderr, "con xong", os.Args[2:])
	os.Exit(7)
}

func web(tlsc *tls.Config, name string) {
	mux := http.NewServeMux()
	var hits int64
	mux.HandleFunc("/echo", func(w http.ResponseWriter, r *http.Request) {
		atomic.AddInt64(&hits, 1)
		b, _ := io.ReadAll(r.Body)
		w.Header().Set("X-Dai", fmt.Sprint(len(b)))
		fmt.Fprintf(w, "%s %s %x", r.Method, r.URL.Query().Get("q"), sha256.Sum256(b))
	})
	mux.HandleFunc("/cham", func(w http.ResponseWriter, r *http.Request) {
		select {
		case <-r.Context().Done():
		case <-time.After(20 * time.Second):
		}
	})
	mux.HandleFunc("/dong", func(w http.ResponseWriter, r *http.Request) {
		for i := 0; i < 5; i++ {
			fmt.Fprintf(w, "khoi %d\n", i)
			w.(http.Flusher).Flush()
			time.Sleep(5 * time.Millisecond)
		}
	})
	l, err := net.Listen("tcp", "127.0.0.1:0")
	must(err)
	s := &http.Server{Handler: mux, TLSConfig: tlsc}
	scheme := "http"
	if tlsc != nil {
		l = tls.NewListener(l, tlsc)
		scheme = "https"
	}
	go s.Serve(l)
	cl := &http.Client{Timeout: 30 * time.Second, Transport: &http.Transport{TLSClientConfig: &tls.Config{InsecureSkipVerify: true}, MaxIdleConnsPerHost: 8}}
	base := scheme + "://" + l.Addr().String()
	var wg sync.WaitGroup
	res := make([]string, 60)
	for i := range res {
		wg.Add(1)
		go func(i int) {
			defer wg.Done()
			body := bytes.Repeat([]byte{byte(i)}, i*977)
			r, err := cl.Post(fmt.Sprintf("%s/echo?q=%d", base, i), "x", bytes.NewReader(body))
			if err != nil {
				res[i] = "LOI " + err.Error()
				return
			}
			b, _ := io.ReadAll(r.Body)
			r.Body.Close()
			res[i] = fmt.Sprint(r.StatusCode, " ", r.Header.Get("X-Dai"), " ", string(b))
		}(i)
	}
	wg.Wait()
	h := sha256.New()
	for _, s := range res {
		if strings.HasPrefix(s, "LOI") {
			fmt.Println(s)
		}
		fmt.Fprintln(h, s)
	}
	fmt.Printf("%s %x %d\n", name, h.Sum(nil), hits)
	r, err := cl.Get(base + "/dong")
	must(err)
	b, _ := io.ReadAll(r.Body)
	fmt.Printf("%q\n", b)
	ctx, cancel := context.WithTimeout(context.Background(), 60*time.Millisecond)
	rq, _ := http.NewRequestWithContext(ctx, "GET", base+"/cham", nil)
	_, err = cl.Do(rq)
	cancel()
	fmt.Println("qua gio:", errors.Is(err, context.DeadlineExceeded))
	must(s.Shutdown(context.Background()))
	_, err = net.DialTimeout("tcp", l.Addr().String(), 5*time.Second)
	fmt.Println("da dong:", err != nil)
}

func main() {
	if len(os.Args) > 1 && os.Args[1] == "con" {
		child()
	}
	// luồng và kênh
	var wg sync.WaitGroup
	ch := make(chan int)
	var sum int64
	for i := 0; i < 200; i++ {
		wg.Add(1)
		go func() {
			defer wg.Done()
			for v := range ch {
				atomic.AddInt64(&sum, int64(v))
			}
		}()
	}
	for i := 0; i < 50000; i++ {
		ch <- i
	}
	close(ch)
	wg.Wait()
	fmt.Println("kenh", sum)
	// mã hóa
	key := sha256.Sum256([]byte("khoa"))
	blk, _ := aes.NewCipher(key[:])
	g, _ := cipher.NewGCM(blk)
	msg := bytes.Repeat([]byte("vigil engine "), 20000)
	ct := g.Seal(nil, make([]byte, 12), msg, []byte("ad"))
	pt, err := g.Open(nil, make([]byte, 12), ct, []byte("ad"))
	fmt.Println("gcm", hex.EncodeToString(ct[len(ct)-16:]), err, bytes.Equal(pt, msg))
	m := hmac.New(sha512.New, key[:])
	m.Write(msg)
	fmt.Printf("hmac %x\nmd5 %x\n", m.Sum(nil), md5.Sum(msg))
	ed := ed25519.NewKeyFromSeed(key[:])
	sg := ed25519.Sign(ed, msg)
	fmt.Printf("ed %x %v\n", sg, ed25519.Verify(ed.Public().(ed25519.PublicKey), msg, sg))
	rk, err := rsa.GenerateKey(rand.Reader, 2048)
	must(err)
	dg := sha256.Sum256(msg)
	rs, err := rsa.SignPKCS1v15(rand.Reader, rk, 5, dg[:])
	fmt.Println("rsa", err, rsa.VerifyPKCS1v15(&rk.PublicKey, 5, dg[:], rs))
	e := new(big.Int).Exp(big.NewInt(3), new(big.Int).SetBytes(dg[:]), new(big.Int).Sub(new(big.Int).Lsh(big.NewInt(1), 2203), big.NewInt(1)))
	fmt.Printf("bigint %x\n", md5.Sum(e.Bytes()))
	// mạng
	web(nil, "http")
	ck, _ := ecdsa.GenerateKey(elliptic.P256(), rand.Reader)
	tp := &x509.Certificate{SerialNumber: big.NewInt(1), Subject: pkix.Name{CommonName: "thu"}, NotBefore: time.Now().Add(-time.Hour), NotAfter: time.Now().Add(time.Hour)}
	der, err := x509.CreateCertificate(rand.Reader, tp, tp, &ck.PublicKey, ck)
	must(err)
	web(&tls.Config{Certificates: []tls.Certificate{{Certificate: [][]byte{der}, PrivateKey: ck}}}, "https")
	uc, err := net.ListenPacket("udp", "127.0.0.1:0")
	must(err)
	d, _ := net.Dial("udp", uc.LocalAddr().String())
	d.Write([]byte("goi udp"))
	buf := make([]byte, 99)
	n, from, err := uc.ReadFrom(buf)
	fmt.Println(string(buf[:n]), err, from.String() == d.LocalAddr().String())
	uc.SetReadDeadline(time.Now().Add(30 * time.Millisecond))
	_, _, err = uc.ReadFrom(buf)
	fmt.Println("het gio udp:", errors.Is(err, os.ErrDeadlineExceeded))
	ips, err := net.LookupHost("localhost")
	fmt.Println("localhost", len(ips) > 0, err)
	// tiến trình con
	me, err := os.Executable()
	must(err)
	for k := 0; k < 3; k++ {
		c := exec.Command(me, "con", "a b", `x"y`, `d\`, "")
		c.Stdin = strings.NewReader("mot\nhai\nba\n")
		c.Env = append(os.Environ(), "THU=giá trị "+fmt.Sprint(k))
		var o, er bytes.Buffer
		c.Stdout, c.Stderr = &o, &er
		err = c.Run()
		var ee *exec.ExitError
		fmt.Printf("%q %q %v\n", o.String(), er.String(), errors.As(err, &ee) && ee.ExitCode() == 7)
	}
	ctx, cancel := context.WithTimeout(context.Background(), 400*time.Millisecond)
	c := exec.CommandContext(ctx, me, "con")
	pr, pw, _ := os.Pipe()
	defer pw.Close()
	c.Stdin = pr
	c.WaitDelay = time.Second
	t0 := time.Now()
	err = c.Run()
	cancel()
	fmt.Println("giet con:", err != nil, time.Since(t0) < 15*time.Second)
	// tệp
	dir, err := os.MkdirTemp("", "thu")
	must(err)
	for i := 0; i < 40; i++ {
		p := filepath.Join(dir, fmt.Sprintf("d%d", i%5), fmt.Sprintf("tệp %02d.txt", i))
		must(os.MkdirAll(filepath.Dir(p), 0o755))
		must(os.WriteFile(p, bytes.Repeat([]byte{byte(i)}, i*1000), 0o644))
	}
	must(os.Rename(filepath.Join(dir, "d1"), filepath.Join(dir, "đổi tên")))
	var all []string
	filepath.WalkDir(dir, func(p string, e fs.DirEntry, err error) error {
		r, _ := filepath.Rel(dir, p)
		if e.IsDir() {
			all = append(all, filepath.ToSlash(r))
			return err
		}
		inf, _ := e.Info()
		all = append(all, fmt.Sprint(filepath.ToSlash(r), " ", inf.Size()))
		return err
	})
	sort.Strings(all)
	fmt.Println(len(all), all)
	f, err := os.OpenFile(filepath.Join(dir, "nối"), os.O_CREATE|os.O_RDWR|os.O_APPEND, 0o600)
	must(err)
	f.WriteString("một ")
	f.WriteString("hai")
	f.Seek(0, 0)
	bb, _ := io.ReadAll(f)
	must(os.Truncate(f.Name(), 3)) // tay cầm chỉ nối thêm thì Windows không cho cắt
	st, _ := f.Stat()
	fmt.Println(string(bb), st.Size(), st.Mode().IsRegular())
	tm := time.Date(2020, 2, 29, 1, 2, 3, 0, time.UTC)
	must(os.Chtimes(f.Name(), tm, tm))
	st, _ = os.Stat(f.Name())
	fmt.Println(st.ModTime().UTC())
	f.Close()
	_, err = os.Stat(filepath.Join(dir, "không có"))
	fmt.Println(os.IsNotExist(err), os.RemoveAll(dir))
	// chữ, thời gian, nén
	re := regexp.MustCompile(`(\w+)@(\w+)\.com`)
	fmt.Println(re.ReplaceAllString("ai@noi.com va ban@day.com", "$2:$1"))
	template.Must(template.New("t").Parse("{{range $i, $e := .}}{{$i}}={{$e | printf \"%05.2f\"}};{{end}}\n")).Execute(os.Stdout, []float64{1.234, 1e3, -0.5})
	var z bytes.Buffer
	fw, _ := flate.NewWriter(&z, 9)
	fw.Write(msg)
	fw.Close()
	fmt.Printf("nen %d %x\n", z.Len(), md5.Sum(z.Bytes()))
	js, _ := json.MarshalIndent(map[string]any{"b": []int{1, 2}, "a": 1.5, "ệ": nil}, "", " ")
	fmt.Println(string(js))
	tk := time.NewTicker(10 * time.Millisecond)
	t0 = time.Now()
	for i := 0; i < 10; i++ {
		<-tk.C
	}
	el := time.Since(t0)
	fmt.Println("nhip:", el >= 90*time.Millisecond, el < 2*time.Second)
	sc := make(chan os.Signal, 1)
	signal.Notify(sc, os.Interrupt)
	signal.Stop(sc)
	defer func() { fmt.Println("bat:", recover()); var p *int; defer func() { fmt.Println("nil:", recover()); os.Exit(3) }(); fmt.Println(*p) }()
	var a []int
	fmt.Println(a[len(os.Args)+5])
}
