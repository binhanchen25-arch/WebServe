document.querySelector('form').addEventListener('submit', async (event) => {
  event.preventDefault();
  const form = event.currentTarget;
  const output = form.querySelector('output');
  const button = form.querySelector('button');
  button.disabled = true;
  try {
    const response = await fetch(form.action, {method: 'POST', body: new URLSearchParams(new FormData(form))});
    output.textContent = `${response.status}: ${await response.text()}`;
  } catch (_) {
    output.textContent = '请求失败，请检查网络后重试。';
  } finally { button.disabled = false; }
});
