package main

import (
	"bytes"
	"compress/gzip"
	"crypto/sha256"
	"encoding/json"
	"fmt"
	"io"
	"math/big"
	"os"
	"path/filepath"
	"runtime"
	"sort"
	"strings"
	"sync"
	"time"
)

type rec struct {
	Name string   `json:"name"`
	Tags []string `json:"tags"`
	X    float64  `json:"x"`
}

func main() {
	var wg sync.WaitGroup
	var mu sync.Mutex
	total := 0
	ch := make(chan int, 16)
	for w := 0; w < 8; w++ {
		wg.Add(1)
		go func() {
			defer wg.Done()
			for v := range ch {
				mu.Lock()
				total += v * v
				mu.Unlock()
			}
		}()
	}
	for i := 0; i < 20000; i++ {
		ch <- i
	}
	close(ch)
	wg.Wait()
	fmt.Println("tong", total)
	fmt.Printf("sha %x\n", sha256.Sum256([]byte(strings.Repeat("vigil", 10000))))
	b, _ := json.Marshal([]rec{{"a", []string{"x", "y"}, 1.25}, {"b", nil, 1e-9}})
	var back []rec
	fmt.Println(string(b), json.Unmarshal(b, &back), back[1].X)
	var z bytes.Buffer
	gz := gzip.NewWriter(&z)
	io.WriteString(gz, strings.Repeat("the quick brown fox ", 5000))
	gz.Close()
	r, _ := gzip.NewReader(&z)
	out, _ := io.ReadAll(r)
	fmt.Println("gzip", len(out))
	f := big.NewInt(1)
	for i := int64(1); i <= 200; i++ {
		f.Mul(f, big.NewInt(i))
	}
	fmt.Println("200! ", f.String()[:40])
	dir, err := os.MkdirTemp("", "vg")
	if err != nil {
		fmt.Println(err)
		os.Exit(1)
	}
	for i := 0; i < 5; i++ {
		os.WriteFile(filepath.Join(dir, fmt.Sprintf("f%d.txt", i)), []byte("xin chào"), 0o644)
	}
	es, _ := os.ReadDir(dir)
	names := []string{}
	for _, e := range es {
		names = append(names, e.Name())
	}
	sort.Strings(names)
	fmt.Println(names, os.RemoveAll(dir))
	func() {
		defer func() { fmt.Println("recover:", recover()) }()
		var p *rec
		fmt.Println(p.Name)
	}()
	func() {
		defer func() { fmt.Println("recover:", recover()) }()
		d := 0
		fmt.Println(1 / d)
	}()
	t := time.Now()
	time.Sleep(30 * time.Millisecond)
	d := time.Since(t)
	fmt.Println("ngu", d >= 30*time.Millisecond && d < 200*time.Millisecond)
	runtime.GC()
	fmt.Println("xong")
}
